/* wup_hexen.c: Native libwup backend for Hexen: Beyond Heretic (4-Level Demo / Retail WAD) on Wii U GamePad.
 *  - Video: Direct 8-bit paletted blit from Hexen's 320x200 I_VideoBuffer to wup_screen8()
 *           with 3 aspect modes toggled by MINUS: 768x480 (4:3), 854x480 (full), 640x400 (2x).
 *  - Controls: Twin-Stick Dark Fantasy FPS + JUMP (ZL) + Look Up/Down + Artifacts + Touch HUD!
 *      Left Stick    : Move & Strafe       | Right Stick X : Turn   | Right Stick Y : Look Up/Down
 *      D-Pad         : Move / Turn / Menus | ZR / Y        : Attack / Cast (with rumble!)
 *      ZL            : JUMP ('/')          | A             : Use / Switch / Confirm
 *      B             : Use Artifact / Back | L / R         : Prev / Next Weapon (1..4)
 *      X             : Automap (TAB)       | PLUS (+)      : Menu (ESC)
 *      Touch bottom  : Prev Artifact / Quick Weapons 1..4 / Next Artifact | MINUS : Aspect Ratio
 *      HOME          : Clean exit to Homebrew Menu. */
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wup.h"
#include "wup_doom.h"
#include "h2def.h"
#include "doomkeys.h"
#include "d_event.h"
#include "i_video.h"
#include "i_videohr.h"
#include "i_cdmus.h"
#include "i_input.h"
#include "i_joystick.h"
#include "i_system.h"
#include "i_timer.h"
#include "i_endoom.h"
#include "m_argv.h"
#include "m_controls.h"
#include "net_client.h"
#include "net_defs.h"
#include "net_io.h"
#include "net_loop.h"
#include "net_query.h"
#include "net_sdl.h"
#include "net_server.h"
#include "v_video.h"
#include "w_wad.h"
#include "z_zone.h"

WUP_APP("Hexen");

extern void D_DoomMain(void);
extern int graphical_startup;

/* ---------------- Global State ---------------- */
static uint32_t t0_us = 0;
static uint32_t rumble_until_ms = 0;
static int rumble_active = 0;
static int large_rest_taken = 0;
static int audio_muted = 0;
static char pak_path[192] = "";
static char save_dir[64] = "/save/hexen";
static jmp_buf quit_jmp;
static int quit_jmp_armed = 0;

/* ---------------- Video State (i_video.h) ---------------- */
static pixel_t video_buf_mem[SCREENWIDTH * SCREENHEIGHT] __attribute__((aligned(4)));
pixel_t *I_VideoBuffer = video_buf_mem;
char *video_driver = "";
boolean screenvisible = true;
int vanilla_keyboard_mapping = 1;
boolean screensaver_mode = false;
int usegamma = 0;
int screen_width = SCREENWIDTH;
int screen_height = SCREENHEIGHT;
int fullscreen = 1;
int aspect_ratio_correct = 1;
int integer_scaling = 0;
int smooth_pixel_scaling = 0;
int vga_porch_flash = 0;
int force_software_renderer = 1;
int png_screenshots = 0;
char *window_position = "center";
unsigned int joywait = 0;
int usemouse = 0;

static uint8_t *fb8 = NULL;
static int fb8_stride = 0;
static int aspect_mode = 0; /* 0 = 768x480 (4:3), 1 = 854x480 (full), 2 = 640x400 (2x) */
static uint16_t lut_x[GFX_W];
static int dst_x0 = 0, dst_y0 = 0, dst_w = 768, dst_h = 480;
static uint8_t row_buf[GFX_W + 4] __attribute__((aligned(4)));
static uint8_t cur_pal[768];
static int pal_dirty = 0;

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

void wup_doom_cycle_aspect(void) {
    aspect_mode = (aspect_mode + 1) % 3;
    rebuild_scale_lut();
}

/* ---------------- Timer & Rumble ---------------- */
static uint32_t get_ticks_ms(void) {
    return (wup_us() - t0_us) / 1000u;
}

void wup_doom_rumble(int ms) {
    uint32_t until = get_ticks_ms() + (uint32_t)ms;
    if (until > rumble_until_ms) rumble_until_ms = until;
    if (!rumble_active) { rumble_active = 1; wup_rumble(1); }
}

static void update_rumble(void) {
    if (rumble_active && (int32_t)(get_ticks_ms() - rumble_until_ms) >= 0) {
        rumble_until_ms = 0; rumble_active = 0; wup_rumble(0);
    }
}

void I_InitTimer(void) { t0_us = wup_us(); }
int I_GetTime(void) { return (int)((uint64_t)(wup_us() - t0_us) * TICRATE / 1000000ull); }
int I_GetTimeMS(void) { return (int)get_ticks_ms(); }
void I_Sleep(int ms) { if (ms > 0) wup_sleep(ms); }
void I_WaitVBL(int count) { if (count > 0) wup_sleep(count * 1000 / 70); }

/* ---------------- Video (i_video.h) ---------------- */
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
    V_RestoreBuffer();
}

void I_InitGraphics(void) {
    init_video_early();
    memset(I_VideoBuffer, 0, SCREENWIDTH * SCREENHEIGHT * sizeof(pixel_t));
    V_RestoreBuffer();
    {
        int pal_lump = W_CheckNumForName("PLAYPAL");
        if (pal_lump >= 0)
            I_SetPalette((byte *)W_CacheLumpNum(pal_lump, PU_CACHE));
    }
}

void I_GraphicsCheckCommandLine(void) {}
void I_ShutdownGraphics(void) {}

void I_SetPalette(byte *palette) {
    if (!palette) return;
    for (int i = 0; i < 256; i++) {
        uint8_t r = gammatable[usegamma][palette[i * 3 + 0]];
        uint8_t g = gammatable[usegamma][palette[i * 3 + 1]];
        uint8_t b = gammatable[usegamma][palette[i * 3 + 2]];
        cur_pal[i * 3 + 0] = r;
        cur_pal[i * 3 + 1] = g;
        cur_pal[i * 3 + 2] = b;
        wup_palette(i, ((uint32_t)r << 16) | ((uint32_t)g << 8) | b);
    }
    pal_dirty = 0;
}

int I_GetPaletteIndex(int r, int g, int b) {
    int best = 0, best_d = 0x7fffffff;
    for (int i = 0; i < 256; i++) {
        int dr = r - cur_pal[i * 3 + 0];
        int dg = g - cur_pal[i * 3 + 1];
        int db = b - cur_pal[i * 3 + 2];
        int d = dr * dr + dg * dg + db * db;
        if (d < best_d) { best_d = d; best = i; if (d == 0) break; }
    }
    return best;
}

void I_UpdateNoBlit(void) {}

void I_FinishUpdate(void) {
    if (!fb8 || !I_VideoBuffer) return;
    const uint8_t *src = (const uint8_t *)I_VideoBuffer;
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

void I_ReadScreen(pixel_t *scr) {
    if (I_VideoBuffer && scr) memcpy(scr, I_VideoBuffer, SCREENWIDTH * SCREENHEIGHT * sizeof(pixel_t));
}
void I_BeginRead(void) {}
void I_SetWindowTitle(const char *t) { (void)t; }
void I_CheckIsScreensaver(void) {}
void I_SetGrabMouseCallback(grabmouse_callback_t f) { (void)f; }
void I_DisplayFPSDots(boolean d) { (void)d; }
void I_BindVideoVariables(void) {}
void I_InitWindowTitle(void) {}
void I_RegisterWindowIcon(const unsigned int *ic, int w, int h) { (void)ic; (void)w; (void)h; }
void I_InitWindowIcon(void) {}
void I_EnableLoadingDisk(int x, int y) { (void)x; (void)y; }
void I_GetWindowPosition(int *x, int *y, int w, int h) { (void)w; (void)h; if (x) *x = 0; if (y) *y = 0; }
void V_EnableLoadingDisk(const char *lump, int x, int y) { (void)lump; (void)x; (void)y; }
void V_BeginRead(size_t n) { (void)n; }
void V_DrawDiskIcon(void) {}
void V_RestoreDiskBackground(void) {}
void I_Endoom(byte *d) { (void)d; }

/* ---------------- Hexen VGA Startup Screen Stubs (i_videohr.h) ---------------- */
boolean I_SetVideoModeHR(void) { return false; }
void I_UnsetVideoModeHR(void) {}
void I_SetWindowTitleHR(const char *title) { (void)title; }
void I_ClearScreenHR(void) {}
void I_SlamBlockHR(int x, int y, int w, int h, const byte *src) { (void)x; (void)y; (void)w; (void)h; (void)src; }
void I_SlamHR(const byte *buffer) { (void)buffer; }
void I_InitPaletteHR(void) {}
void I_SetPaletteHR(const byte *palette) { (void)palette; }
void I_FadeToPaletteHR(const byte *palette) { (void)palette; }
void I_BlackPaletteHR(void) {}
boolean I_CheckAbortHR(void) { return false; }

/* ---------------- Hexen CD Audio Stubs (i_cdmus.h) -> forces OPL2 .MUS ---------------- */
int cd_Error = 0;
int I_CDMusInit(void) { return -1; }
void I_CDMusPrintStartup(void) {}
int I_CDMusPlay(int track) { (void)track; return -1; }
int I_CDMusStop(void) { return 0; }
int I_CDMusResume(void) { return 0; }
int I_CDMusSetVolume(int volume) { (void)volume; return 0; }
int I_CDMusFirstTrack(void) { return 0; }
int I_CDMusLastTrack(void) { return 0; }
int I_CDMusTrackLength(int track) { (void)track; return 0; }

/* ---------------- DEH / Glob Minimal Stubs ---------------- */
const char *DEH_String(const char *s) { return s; }
void *I_StartMultiGlob(const char *dir, int flags, const char *glob, ...) { (void)dir; (void)flags; (void)glob; return NULL; }
const char *I_NextGlob(void *g) { (void)g; return NULL; }
void I_EndGlob(void *g) { (void)g; }

/* ---------------- Input (Twin-Stick FPS + JUMP + Inventory + Touch) ---------------- */
float mouse_acceleration = 2.0f;
int mouse_threshold = 10;
int use_analog = 0;
int joystick_turn_sensitivity = 10;
int joystick_move_sensitivity = 10;
int joystick_look_sensitivity = 10;
void I_BindInputVariables(void) {}
void I_ReadMouse(void) {}
void I_StartTextInput(int x1, int y1, int x2, int y2) { (void)x1; (void)y1; (void)x2; (void)y2; }
void I_StopTextInput(void) {}
void I_HandleKeyboardEvent(SDL_Event *e) { (void)e; }
void I_HandleMouseEvent(SDL_Event *e) { (void)e; }
void I_InitJoystick(void) {}
void I_ShutdownJoystick(void) {}
void I_BindJoystickVariables(void) {}

static void post_key(int down, int key) {
    event_t ev;
    memset(&ev, 0, sizeof ev);
    ev.type = down ? ev_keydown : ev_keyup;
    ev.data1 = key;
    ev.data2 = (key >= 32 && key < 127) ? key : 0;
    D_PostEvent(&ev);
}

static unsigned prev_btn = 0;
static int prev_touch_key = 0;
static int cur_weapon_slot = 1; /* Hexen has 4 class weapons (1..4) */
static int prev_rstick_y = 0;
static int prev_lstick_x = 0, prev_lstick_y = 0;
static int autorun_posted = 0;

static void sync_key(unsigned cur, unsigned prev, unsigned mask, int key) {
    int now = (cur & mask) != 0, old = (prev & mask) != 0;
    if (now != old) post_key(now, key);
}

void I_StartFrame(void) {}

void I_StartTic(void) {
    unsigned b = wup_buttons();
    if (b & WUP_HOME) wup_doom_quit(0);

    /* Autorun enabled by default */
    if (!autorun_posted) {
        autorun_posted = 1;
        post_key(1, KEY_RSHIFT);
    }

    if ((b & WUP_MINUS) && !(prev_btn & WUP_MINUS))
        wup_doom_cycle_aspect();

    /* D-Pad (menus + movement) */
    sync_key(b, prev_btn, WUP_UP,    KEY_UPARROW);
    sync_key(b, prev_btn, WUP_DOWN,  KEY_DOWNARROW);
    sync_key(b, prev_btn, WUP_LEFT,  KEY_LEFTARROW);
    sync_key(b, prev_btn, WUP_RIGHT, KEY_RIGHTARROW);

    /* Actions: ZR/Y = Attack, ZL = JUMP ('/'), X = Automap, PLUS = Menu */
    sync_key(b, prev_btn, WUP_ZR | WUP_Y, KEY_RCTRL);
    sync_key(b, prev_btn, WUP_ZL,         '/');          /* Hexen Jump! */
    sync_key(b, prev_btn, WUP_X,          KEY_TAB);
    sync_key(b, prev_btn, WUP_PLUS,       KEY_ESCAPE);

    /* A: on Title/Demo = Open Menu (ESC); in Menu/Prompt = Confirm (ENTER + 'y'); in Game = Use/Switch (SPACE) */
    int a_now = (b & WUP_A) != 0, a_old = (prev_btn & WUP_A) != 0;
    if (a_now != a_old) {
        if (MenuActive || askforquit) {
            post_key(a_now, KEY_ENTER);
            post_key(a_now, 'y');
        } else if (gamestate != GS_LEVEL || demoplayback) {
            post_key(a_now, KEY_ESCAPE);
        } else {
            post_key(a_now, ' ');
        }
    }

    /* B: in Menu/Prompt = Back (BACKSPACE + 'n'); in Game = Use Artifact (ENTER) */
    int b_now = (b & WUP_B) != 0, b_old = (prev_btn & WUP_B) != 0;
    if (b_now != b_old) {
        if (MenuActive || askforquit) {
            post_key(b_now, KEY_BACKSPACE);
            post_key(b_now, 'n');
        } else {
            post_key(b_now, KEY_ENTER);
        }
    }

    /* L / R: Prev / Next Weapon (1..4 in Hexen) */
    if ((b & WUP_L) && !(prev_btn & WUP_L)) {
        cur_weapon_slot = cur_weapon_slot > 1 ? cur_weapon_slot - 1 : 4;
        post_key(1, '0' + cur_weapon_slot); post_key(0, '0' + cur_weapon_slot);
    }
    if ((b & WUP_R) && !(prev_btn & WUP_R)) {
        cur_weapon_slot = cur_weapon_slot < 4 ? cur_weapon_slot + 1 : 1;
        post_key(1, '0' + cur_weapon_slot); post_key(0, '0' + cur_weapon_slot);
    }

    /* Left Stick: Forward/Back + Strafe Left/Right */
    int lx = wup_stick(0, 0), ly = wup_stick(0, 1);
    int ls_y = (ly > 260) ? 1 : (ly < -260) ? -1 : 0;
    int ls_x = (lx > 260) ? 1 : (lx < -260) ? -1 : 0;
    if (ls_y != prev_lstick_y) {
        if (prev_lstick_y == 1) post_key(0, KEY_UPARROW);
        if (prev_lstick_y == -1) post_key(0, KEY_DOWNARROW);
        if (ls_y == 1) post_key(1, KEY_UPARROW);
        if (ls_y == -1) post_key(1, KEY_DOWNARROW);
        prev_lstick_y = ls_y;
    }
    if (ls_x != prev_lstick_x) {
        if (prev_lstick_x == -1) post_key(0, ',');
        if (prev_lstick_x == 1)  post_key(0, '.');
        if (ls_x == -1) post_key(1, ',');
        if (ls_x == 1)  post_key(1, '.');
        prev_lstick_x = ls_x;
    }

    /* Right Stick: Analog Turn (X) + Look Up/Down (Y) */
    int rx = wup_stick(1, 0), ry = wup_stick(1, 1);
    if (rx > 140 || rx < -140) {
        int mag = (rx > 0) ? (rx - 140) : (rx + 140);
        int dx = (mag * 34) / (WUP_STICK_MAX - 140);
        event_t mev; memset(&mev, 0, sizeof mev);
        mev.type = ev_mouse; mev.data2 = dx;
        D_PostEvent(&mev);
    }
    int rs_y = (ry > 360) ? 1 : (ry < -360) ? -1 : 0;
    if (rs_y != prev_rstick_y) {
        if (prev_rstick_y == 1)  post_key(0, KEY_PGDN);
        if (prev_rstick_y == -1) post_key(0, KEY_DEL);
        if (rs_y == 1)  post_key(1, KEY_PGDN);
        if (rs_y == -1) post_key(1, KEY_DEL);
        prev_rstick_y = rs_y;
    }

    /* Touch HUD: top corners = Menu/Map, bottom strip = Inv Left / Weapons 1..4 / Inv Right */
    int tx = 0, ty = 0, down = wup_touch(&tx, &ty);
    int tkey = 0;
    if (down) {
        if (ty < 80 && tx < 140) tkey = KEY_ESCAPE;
        else if (ty < 80 && tx > GFX_W - 140) tkey = KEY_TAB;
        else if (ty >= 390) {
            if (tx < 130) tkey = '[';
            else if (tx > GFX_W - 130) tkey = ']';
            else {
                int slot = 1 + ((tx - 130) * 4) / (GFX_W - 260);
                if (slot < 1) slot = 1; if (slot > 4) slot = 4;
                cur_weapon_slot = slot;
                tkey = '0' + slot;
            }
        }
    }
    if (tkey != prev_touch_key) {
        if (prev_touch_key) post_key(0, prev_touch_key);
        if (tkey) post_key(1, tkey);
        prev_touch_key = tkey;
    }

    prev_btn = b;
}

/* ---------------- System & Zone Memory (Double-Pool via z_zone.c) ---------------- */
byte *I_ZoneBase(int *size) {
    byte *p = NULL;
    for (int kb = 1280; kb >= 480; kb -= 16) {
        *size = kb * 1024;
        p = (byte *)malloc((size_t)(*size));
        if (p) break;
    }
    if (!p) I_Error("RAM insuffisante pour Hexen Zone !");
    return p;
}

void I_Init(void) {}
void I_AtExit(atexit_func_t func, boolean run_if_error) { (void)func; (void)run_if_error; }
void I_Quit(void) { wup_doom_quit(0); }

void I_Error(const char *error, ...) {
    char msg[192];
    va_list ap;
    va_start(ap, error);
    vsnprintf(msg, sizeof msg, error, ap);
    va_end(ap);
    wup_log("[hexen] ERROR: "); wup_log(msg); wup_log("\n");
    wup_doom_show_error("HEXEN - ERREUR", msg, "Verifiez hexen1.pak ou hexen.wad dans /apps/hexen/");
    wup_doom_quit(1);
}

void I_Tactile(int on, int off, int total) { (void)on; (void)off; (void)total; }
void *I_Realloc(void *ptr, size_t size) {
    void *r = realloc(ptr, size);
    if (!r && size) I_Error("I_Realloc failed (%u)", (unsigned)size);
    return r;
}
boolean I_GetMemoryValue(unsigned int offset, void *value, int size) { (void)offset; (void)value; (void)size; return false; }
void I_PrintStartupBanner(const char *gamedescription) { (void)gamedescription; }
void I_PrintDivider(void) {}
void I_PrintBanner(const char *text) { (void)text; }
boolean I_ConsoleStdout(void) { return false; }
boolean I_ConsoleIsTTY(void) { return false; }

/* ---------------- Single-Player NET_* Stubs ---------------- */
boolean net_client_connected = false;
boolean drone = false;
boolean net_client_received_wait_data = false;
net_waitdata_t net_client_wait_data;
char *net_client_reject_reason = NULL;
net_module_t net_loop_client_module;
net_module_t net_loop_server_module;
net_module_t net_sdl_module;

void NET_Init(void) {}
void NET_BindVariables(void) {}
void NET_CL_Run(void) {}
void NET_SV_Run(void) {}
void NET_SV_Init(void) {}
void NET_SV_Shutdown(void) {}
void NET_SV_AddModule(net_module_t *m) { (void)m; }
void NET_SV_RegisterWithMaster(void) {}
boolean NET_CL_Connect(net_addr_t *a, net_connect_data_t *d) { (void)a; (void)d; return false; }
void NET_CL_Disconnect(void) {}
void NET_CL_SendTiccmd(ticcmd_t *t, int maketic) { (void)t; (void)maketic; }
boolean NET_CL_GetSettings(net_gamesettings_t *s) { (void)s; return false; }
void NET_CL_StartGame(net_gamesettings_t *s) { (void)s; }
void NET_CL_Init(void) {}
void NET_CL_LaunchGame(void) {}
void NET_InitLoopback(void) {}
void NET_WaitForLaunch(void) {}
net_addr_t *NET_ResolveAddress(net_context_t *c, const char *a) { (void)c; (void)a; return NULL; }
void NET_ReferenceAddress(net_addr_t *a) { (void)a; }
void NET_ReleaseAddress(net_addr_t *a) { (void)a; }
char *NET_AddrToString(net_addr_t *a) { (void)a; return ""; }
net_addr_t *NET_FindLANServer(void) { return NULL; }
void NET_QueryAddress(const char *a) { (void)a; }
void NET_LANQuery(void) {}
void NET_MasterQuery(void) {}
void NET_DedicatedServer(void) {}
void NET_SV_DisconnectClient(void *c) { (void)c; }

/* ---------------- Helpers for wup_doom.h / w_file_stdc.c ---------------- */
const char *wup_doom_pak_path(void) { return pak_path; }
const char *wup_doom_savedir(void)  { return save_dir; }
int wup_doom_is_muted(void)         { return audio_muted; }
void wup_doom_poll_analog(void)     {}

void wup_doom_show_error(const char *title, const char *line1, const char *line2) {
    wup_rumble(0);
    wup_doom_audio_shutdown();
    wup_screen();
    gfx_fill(0, 0, GFX_W, GFX_H, RGB(16, 12, 20));
    gfx_rrect(70, 120, GFX_W - 140, 240, 18, RGB(28, 18, 34), 256);
    gfx_rrect_outline(70, 120, GFX_W - 140, 240, 18, 2, RGB(239, 68, 68));
    gfx_text_c(&font_title, GFX_W / 2, 178, title ? title : "HEXEN", RGB(242, 186, 62));
    if (line1) gfx_text_c(&font_body, GFX_W / 2, 232, line1, RGB(240, 240, 245));
    if (line2) gfx_text_c(&font_small, GFX_W / 2, 268, line2, RGB(180, 185, 195));
    gfx_text_c(&font_small, GFX_W / 2, 326, "Appuyez sur A ou HOME pour revenir au Homebrew Menu", RGB(245, 200, 90));
    gfx_present_all();
    while (wup_buttons()) wup_sleep(16);
    for (;;) {
        if (wup_pressed() & (WUP_A | WUP_B | WUP_HOME)) break;
        wup_sleep(20);
    }
}

void wup_doom_quit(int code) {
    (void)code;
    wup_rumble(0);
    wup_doom_audio_shutdown();
    if (quit_jmp_armed) longjmp(quit_jmp, 1);
    exit(0);
}

/* ---------------- Main Entry ---------------- */
int main(void) {
    const wup_handoff_t *ho = wup_handoff();
    audio_muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;
    graphical_startup = 0;

    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, save_dir);

    /* Locate retail hexen.wad OR compressed demo hexen1.pak next to .wup or in /apps/hexen/ */
    const char *dir = wup_app_dir();
    char local_wad[192] = "", local_pak[192] = "";
    const char *cands[6] = {
        NULL, NULL,
        "/apps/hexen/hexen.wad", "/apps/hexen/HEXEN.WAD",
        "/apps/hexen/hexen1.pak", "/apps/hexen/HEXEN1.PAK"
    };
    if (dir && dir[0]) {
        snprintf(local_wad, sizeof local_wad, "%s/hexen.wad", dir);
        snprintf(local_pak, sizeof local_pak, "%s/hexen1.pak", dir);
        cands[0] = local_wad;
        cands[1] = local_pak;
    }
    pak_path[0] = 0;
    for (int i = 0; i < 6; i++) {
        if (cands[i] && fs_filesize(cands[i]) > 0) {
            snprintf(pak_path, sizeof pak_path, "%s", cands[i]);
            break;
        }
    }
    if (!pak_path[0]) {
        wup_doom_show_error("HEXEN - DONNEES MANQUANTES",
            "Fichier hexen1.pak ou hexen.wad introuvable !",
            "Copiez hexen1.pak dans /apps/hexen/ ou installez via + Store.");
        return 0;
    }

    /* Take screen8 + FB1 rest (+404 KB) BEFORE D_DoomMain -> Z_Init! */
    init_video_early();

    static char *fake_argv[9];
    int argc_n = 0;
    fake_argv[argc_n++] = "hexen";
    fake_argv[argc_n++] = "-iwad";
    fake_argv[argc_n++] = pak_path;
    fake_argv[argc_n++] = "-savedir";
    fake_argv[argc_n++] = save_dir;
    fake_argv[argc_n++] = "-noautoload";
#ifdef WUP_HEXEN_TEST_WARP
    fake_argv[argc_n++] = "-warp";
    fake_argv[argc_n++] = "1";
#endif
    fake_argv[argc_n] = NULL;
    myargc = argc_n;
    myargv = fake_argv;

    quit_jmp_armed = 1;
    if (setjmp(quit_jmp) == 0) {
        D_DoomMain();
    }
    quit_jmp_armed = 0;
    wup_rumble(0);
    wup_doom_audio_shutdown();
    return 0;
}
