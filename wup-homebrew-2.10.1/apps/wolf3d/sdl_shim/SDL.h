#pragma once
/* Minimal SDL 1.2 compatibility shim for Wolf4SDL on Wii U GamePad (libwup). */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  Uint8;
typedef int8_t   Sint8;
typedef uint16_t Uint16;
typedef int16_t  Sint16;
typedef uint32_t Uint32;
typedef int32_t  Sint32;

#define SDL_INIT_VIDEO    0x00000020u
#define SDL_INIT_AUDIO    0x00000010u
#define SDL_INIT_JOYSTICK 0x00000200u

#define SDL_SWSURFACE  0x00000000u
#define SDL_HWSURFACE  0x00000001u
#define SDL_HWPALETTE  0x20000000u
#define SDL_DOUBLEBUF  0x40000000u
#define SDL_FULLSCREEN 0x80000000u

#define SDL_LOGPAL  0x01
#define SDL_PHYSPAL 0x02

#define SDL_DISABLE 0
#define SDL_ENABLE  1
#define SDL_IGNORE  0

#define SDL_GRAB_OFF 0
#define SDL_GRAB_ON  1

#define SDL_BUTTON(X)       (1 << ((X) - 1))
#define SDL_BUTTON_LEFT     1
#define SDL_BUTTON_MIDDLE   2
#define SDL_BUTTON_RIGHT    3

#define SDL_HAT_CENTERED 0x00
#define SDL_HAT_UP       0x01
#define SDL_HAT_RIGHT    0x02
#define SDL_HAT_DOWN     0x04
#define SDL_HAT_LEFT     0x08

#define SDL_MUSTLOCK(s) 0

typedef struct {
    Uint8 r, g, b, unused;
} SDL_Color;

typedef struct {
    int ncolors;
    SDL_Color *colors;
} SDL_Palette;

typedef struct {
    SDL_Palette *palette;
    Uint8  BitsPerPixel;
    Uint8  BytesPerPixel;
    Uint32 Rmask, Gmask, Bmask, Amask;
} SDL_PixelFormat;

typedef struct {
    Sint16 x, y;
    Uint16 w, h;
} SDL_Rect;

typedef struct {
    Uint32 flags;
    SDL_PixelFormat *format;
    int w, h;
    Uint16 pitch;
    void *pixels;
} SDL_Surface;

typedef struct {
    SDL_PixelFormat *vfmt;
} SDL_VideoInfo;

typedef struct {
    const void *mem;
    int size;
} SDL_RWops;

typedef int SDL_Joystick;

typedef enum {
    SDLK_UNKNOWN = 0,
    SDLK_BACKSPACE = 8,
    SDLK_TAB = 9,
    SDLK_RETURN = 13,
    SDLK_PAUSE = 19,
    SDLK_ESCAPE = 27,
    SDLK_SPACE = 32,
    SDLK_0 = 48, SDLK_1, SDLK_2, SDLK_3, SDLK_4, SDLK_5, SDLK_6, SDLK_7, SDLK_8, SDLK_9,
    SDLK_a = 97, SDLK_b, SDLK_c, SDLK_d, SDLK_e, SDLK_f, SDLK_g, SDLK_h, SDLK_i, SDLK_j,
    SDLK_k, SDLK_l, SDLK_m, SDLK_n, SDLK_o, SDLK_p, SDLK_q, SDLK_r, SDLK_s, SDLK_t,
    SDLK_u, SDLK_v, SDLK_w, SDLK_x, SDLK_y, SDLK_z,
    SDLK_DELETE = 127,
    SDLK_KP0 = 256, SDLK_KP1, SDLK_KP2, SDLK_KP3, SDLK_KP4, SDLK_KP5, SDLK_KP6, SDLK_KP7, SDLK_KP8, SDLK_KP9,
    SDLK_KP_ENTER = 271,
    SDLK_UP = 273,
    SDLK_DOWN = 274,
    SDLK_RIGHT = 275,
    SDLK_LEFT = 276,
    SDLK_INSERT = 277,
    SDLK_HOME = 278,
    SDLK_END = 279,
    SDLK_PAGEUP = 280,
    SDLK_PAGEDOWN = 281,
    SDLK_F1 = 282, SDLK_F2, SDLK_F3, SDLK_F4, SDLK_F5, SDLK_F6, SDLK_F7, SDLK_F8, SDLK_F9, SDLK_F10, SDLK_F11, SDLK_F12,
    SDLK_NUMLOCK = 300,
    SDLK_CAPSLOCK = 301,
    SDLK_SCROLLOCK = 302,
    SDLK_RSHIFT = 303,
    SDLK_LSHIFT = 304,
    SDLK_RCTRL = 305,
    SDLK_LCTRL = 306,
    SDLK_RALT = 307,
    SDLK_LALT = 308,
    SDLK_PRINT = 316,
    SDLK_LAST = 323
} SDLKey;

typedef enum {
    KMOD_NONE  = 0x0000,
    KMOD_LSHIFT = 0x0001,
    KMOD_RSHIFT = 0x0002,
    KMOD_SHIFT  = 0x0003,
    KMOD_NUM    = 0x1000,
    KMOD_CAPS   = 0x2000
} SDLMod;

enum {
    SDL_NOEVENT = 0,
    SDL_KEYDOWN,
    SDL_KEYUP,
    SDL_MOUSEMOTION,
    SDL_JOYBUTTONDOWN,
    SDL_JOYBUTTONUP,
    SDL_QUIT
};

typedef struct {
    SDLKey sym;
    Uint16 unicode;
    SDLMod mod;
} SDL_keysym;

typedef struct {
    Uint8 type;
    SDL_keysym keysym;
} SDL_KeyboardEvent;

typedef struct {
    Uint8 type;
    Uint8 which;
    Uint8 button;
    Uint8 state;
} SDL_JoyButtonEvent;

typedef union {
    Uint8 type;
    SDL_KeyboardEvent key;
    SDL_JoyButtonEvent jbutton;
} SDL_Event;

int   SDL_Init(Uint32 flags);
void  SDL_Quit(void);
const char *SDL_GetError(void);

const SDL_VideoInfo *SDL_GetVideoInfo(void);
SDL_Surface *SDL_SetVideoMode(int width, int height, int bpp, Uint32 flags);
SDL_Surface *SDL_CreateRGBSurface(Uint32 flags, int w, int h, int depth, Uint32 R, Uint32 G, Uint32 B, Uint32 A);
void  SDL_FreeSurface(SDL_Surface *s);
int   SDL_LockSurface(SDL_Surface *s);
void  SDL_UnlockSurface(SDL_Surface *s);
int   SDL_SetColors(SDL_Surface *s, SDL_Color *colors, int firstcolor, int ncolors);
int   SDL_SetPalette(SDL_Surface *s, int flags, SDL_Color *colors, int firstcolor, int ncolors);
int   SDL_BlitSurface(SDL_Surface *src, SDL_Rect *srcrect, SDL_Surface *dst, SDL_Rect *dstrect);
int   SDL_FillRect(SDL_Surface *dst, SDL_Rect *dstrect, Uint32 color);
int   SDL_Flip(SDL_Surface *s);
Uint32 SDL_MapRGB(const SDL_PixelFormat *fmt, Uint8 r, Uint8 g, Uint8 b);
int   SDL_SaveBMP(SDL_Surface *s, const char *file);

void  SDL_WM_SetCaption(const char *title, const char *icon);
int   SDL_WM_GrabInput(int mode);
int   SDL_ShowCursor(int toggle);
void  SDL_WarpMouse(Uint16 x, Uint16 y);
Uint8 SDL_GetMouseState(int *x, int *y);
Uint8 SDL_EventState(Uint8 type, int state);

int   SDL_PollEvent(SDL_Event *event);
int   SDL_WaitEvent(SDL_Event *event);
SDLMod SDL_GetModState(void);

Uint32 SDL_GetTicks(void);
void   SDL_Delay(Uint32 ms);

int   SDL_NumJoysticks(void);
SDL_Joystick *SDL_JoystickOpen(int index);
void  SDL_JoystickClose(SDL_Joystick *joy);
void  SDL_JoystickUpdate(void);
int   SDL_JoystickNumButtons(SDL_Joystick *joy);
int   SDL_JoystickNumHats(SDL_Joystick *joy);
Sint16 SDL_JoystickGetAxis(SDL_Joystick *joy, int axis);
Uint8 SDL_JoystickGetButton(SDL_Joystick *joy, int button);
Uint8 SDL_JoystickGetHat(SDL_Joystick *joy, int hat);

SDL_RWops *SDL_RWFromMem(void *mem, int size);

/* Wii U GamePad extras exposed to Wolf3D */
void wup_wolf_rumble(int ms);
void wup_wolf_get_sticks(int *lx, int *ly, int *rx, int *ry);
const char *wup_wolf_datadir(void);
int  wup_wolf_ensure_data(void);
void wup_wolf_show_error(const char *msg);

#ifdef __cplusplus
}
#endif
