#ifndef WUP_SDL_H
#define WUP_SDL_H

#include <stdint.h>
#include <stddef.h>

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
#define SDL_ALPHA_OPAQUE  255

#define SDL_WINDOWPOS_CENTERED        0x2FFF0000
#define SDL_WINDOW_FULLSCREEN         0x00000001u
#define SDL_WINDOW_RESIZABLE          0x00000020u
#define SDL_WINDOW_INPUT_GRABBED      0x00000100u
#define SDL_WINDOW_FULLSCREEN_DESKTOP 0x00001001u

#define SDL_RENDERER_SOFTWARE      0x00000001u
#define SDL_RENDERER_ACCELERATED   0x00000002u
#define SDL_RENDERER_PRESENTVSYNC  0x00000004u

#define SDL_PIXELFORMAT_ARGB8888   0x16362004u
#define SDL_TEXTUREACCESS_STATIC   0

#define SDL_MESSAGEBOX_ERROR       0x00000010u
#define SDL_MESSAGEBOX_INFORMATION 0x00000040u

#define SDL_TEXTINPUTEVENT_TEXT_SIZE 32
#define SDL_IGNORE 0

#define SDL_BUTTON(X)      (1 << ((X) - 1))
#define SDL_BUTTON_LEFT    1
#define SDL_BUTTON_MIDDLE  2
#define SDL_BUTTON_RIGHT   3

#define SDL_HAT_UP         0x01
#define SDL_HAT_RIGHT      0x02
#define SDL_HAT_DOWN       0x04
#define SDL_HAT_LEFT       0x08

typedef enum {
    SDL_SCANCODE_UNKNOWN = 0,
    SDL_SCANCODE_A = 4, SDL_SCANCODE_B, SDL_SCANCODE_C, SDL_SCANCODE_D,
    SDL_SCANCODE_E, SDL_SCANCODE_F, SDL_SCANCODE_G, SDL_SCANCODE_H,
    SDL_SCANCODE_I, SDL_SCANCODE_J, SDL_SCANCODE_K, SDL_SCANCODE_L,
    SDL_SCANCODE_M, SDL_SCANCODE_N, SDL_SCANCODE_O, SDL_SCANCODE_P,
    SDL_SCANCODE_Q, SDL_SCANCODE_R, SDL_SCANCODE_S, SDL_SCANCODE_T,
    SDL_SCANCODE_U, SDL_SCANCODE_V, SDL_SCANCODE_W, SDL_SCANCODE_X,
    SDL_SCANCODE_Y, SDL_SCANCODE_Z,
    SDL_SCANCODE_1 = 30, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4,
    SDL_SCANCODE_5, SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8,
    SDL_SCANCODE_9, SDL_SCANCODE_0,
    SDL_SCANCODE_RETURN = 40,
    SDL_SCANCODE_ESCAPE = 41,
    SDL_SCANCODE_BACKSPACE = 42,
    SDL_SCANCODE_TAB = 43,
    SDL_SCANCODE_SPACE = 44,
    SDL_SCANCODE_MINUS = 45,
    SDL_SCANCODE_EQUALS = 46,
    SDL_SCANCODE_LEFTBRACKET = 47,
    SDL_SCANCODE_RIGHTBRACKET = 48,
    SDL_SCANCODE_GRAVE = 53,
    SDL_SCANCODE_CAPSLOCK = 57,
    SDL_SCANCODE_F1 = 58, SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_F4,
    SDL_SCANCODE_F5, SDL_SCANCODE_F6, SDL_SCANCODE_F7, SDL_SCANCODE_F8,
    SDL_SCANCODE_F9, SDL_SCANCODE_F10, SDL_SCANCODE_F11, SDL_SCANCODE_F12,
    SDL_SCANCODE_SCROLLLOCK = 71,
    SDL_SCANCODE_PAUSE = 72,
    SDL_SCANCODE_INSERT = 73,
    SDL_SCANCODE_HOME = 74,
    SDL_SCANCODE_PAGEUP = 75,
    SDL_SCANCODE_DELETE = 76,
    SDL_SCANCODE_END = 77,
    SDL_SCANCODE_PAGEDOWN = 78,
    SDL_SCANCODE_RIGHT = 79,
    SDL_SCANCODE_LEFT = 80,
    SDL_SCANCODE_DOWN = 81,
    SDL_SCANCODE_UP = 82,
    SDL_SCANCODE_KP_MINUS = 86,
    SDL_SCANCODE_KP_PLUS = 87,
    SDL_SCANCODE_KP_ENTER = 88,
    SDL_SCANCODE_KP_2 = 90,
    SDL_SCANCODE_KP_4 = 92,
    SDL_SCANCODE_KP_5 = 93,
    SDL_SCANCODE_KP_6 = 94,
    SDL_SCANCODE_KP_8 = 96,
    SDL_SCANCODE_LCTRL = 224,
    SDL_SCANCODE_LSHIFT = 225,
    SDL_SCANCODE_LALT = 226,
    SDL_SCANCODE_RCTRL = 228,
    SDL_SCANCODE_RSHIFT = 229,
    SDL_SCANCODE_RALT = 230,
    SDL_NUM_SCANCODES = 256
} SDL_Scancode;

typedef enum {
    KMOD_NONE   = 0x0000,
    KMOD_LSHIFT = 0x0001,
    KMOD_RSHIFT = 0x0002,
    KMOD_LCTRL  = 0x0040,
    KMOD_RCTRL  = 0x0080,
    KMOD_LALT   = 0x0100,
    KMOD_RALT   = 0x0200,
    KMOD_NUM    = 0x1000,
    KMOD_CAPS   = 0x2000,
    KMOD_CTRL   = 0x00C0,
    KMOD_SHIFT  = 0x0003,
    KMOD_ALT    = 0x0300
} SDL_Keymod;

typedef struct SDL_Color {
    uint8_t r, g, b, a;
} SDL_Color;

typedef struct SDL_Palette {
    int ncolors;
    SDL_Color *colors;
} SDL_Palette;

typedef struct SDL_PixelFormat {
    uint32_t format;
    SDL_Palette *palette;
    uint8_t BitsPerPixel;
    uint8_t BytesPerPixel;
} SDL_PixelFormat;

typedef struct SDL_Rect {
    int x, y, w, h;
} SDL_Rect;

typedef struct SDL_Surface {
    uint32_t flags;
    SDL_PixelFormat *format;
    int w, h;
    int pitch;
    void *pixels;
} SDL_Surface;

typedef struct SDL_Window   { int dummy; } SDL_Window;
typedef struct SDL_Renderer { int dummy; } SDL_Renderer;
typedef struct SDL_Texture  { int dummy; } SDL_Texture;
typedef struct SDL_Joystick { int dummy; } SDL_Joystick;
typedef struct SDL_RWops    { int dummy; } SDL_RWops;

typedef struct SDL_DisplayMode {
    uint32_t format;
    int w, h;
    int refresh_rate;
    void *driverdata;
} SDL_DisplayMode;

typedef struct SDL_RendererInfo {
    const char *name;
    uint32_t flags;
    uint32_t num_texture_formats;
    uint32_t texture_formats[16];
    int max_texture_width;
    int max_texture_height;
} SDL_RendererInfo;

typedef enum {
    SDL_QUIT = 0x100,
    SDL_KEYDOWN = 0x300,
    SDL_KEYUP = 0x301,
    SDL_TEXTINPUT = 0x303,
    SDL_MOUSEMOTION = 0x400
} SDL_EventType;

typedef struct SDL_Keysym {
    SDL_Scancode scancode;
    int32_t sym;
    uint16_t mod;
} SDL_Keysym;

typedef struct SDL_KeyboardEvent {
    uint32_t type;
    uint8_t state;
    uint8_t repeat;
    SDL_Keysym keysym;
} SDL_KeyboardEvent;

typedef struct SDL_TextInputEvent {
    uint32_t type;
    char text[SDL_TEXTINPUTEVENT_TEXT_SIZE];
} SDL_TextInputEvent;

typedef union SDL_Event {
    uint32_t type;
    SDL_KeyboardEvent key;
    SDL_TextInputEvent text;
} SDL_Event;

#define SDL_MUSTLOCK(S) (0)
static inline int  SDL_LockSurface(SDL_Surface *s) { (void)s; return 0; }
static inline void SDL_UnlockSurface(SDL_Surface *s) { (void)s; }
static inline int  SDL_SaveBMP(SDL_Surface *s, const char *f) { (void)s; (void)f; return 0; }
static inline int  SDL_ShowCursor(int t) { (void)t; return 0; }
static inline int  SDL_SetRelativeMouseMode(int e) { (void)e; return 0; }
static inline void SDL_WarpMouseInWindow(SDL_Window *w, int x, int y) { (void)w; (void)x; (void)y; }
static inline uint8_t SDL_EventState(uint32_t t, int s) { (void)t; (void)s; return 0; }

int           SDL_Init(uint32_t flags);
void          SDL_Quit(void);
const char   *SDL_GetError(void);
uint32_t      SDL_GetTicks(void);
void          SDL_Delay(uint32_t ms);

int           SDL_GetDesktopDisplayMode(int displayIndex, SDL_DisplayMode *mode);
int           SDL_GetWindowDisplayMode(SDL_Window *w, SDL_DisplayMode *mode);
int           SDL_SetWindowDisplayMode(SDL_Window *w, const SDL_DisplayMode *mode);
int           SDL_GetNumRenderDrivers(void);
int           SDL_GetRenderDriverInfo(int index, SDL_RendererInfo *info);

SDL_Window   *SDL_CreateWindow(const char *title, int x, int y, int w, int h, uint32_t flags);
void          SDL_DestroyWindow(SDL_Window *w);
uint32_t      SDL_GetWindowFlags(SDL_Window *w);
int           SDL_SetWindowFullscreen(SDL_Window *w, uint32_t flags);
void          SDL_SetWindowGrab(SDL_Window *w, int grabbed);
void          SDL_SetWindowSize(SDL_Window *w, int width, int height);
void          SDL_SetWindowPosition(SDL_Window *w, int x, int y);
void          SDL_SetWindowMinimumSize(SDL_Window *w, int min_w, int min_h);

SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int index, uint32_t flags);
void          SDL_DestroyRenderer(SDL_Renderer *r);
int           SDL_RenderSetLogicalSize(SDL_Renderer *r, int w, int h);
int           SDL_RenderSetViewport(SDL_Renderer *r, const SDL_Rect *rect);
int           SDL_RenderSetVSync(SDL_Renderer *r, int vsync);
int           SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *sr, const SDL_Rect *dr);
void          SDL_RenderPresent(SDL_Renderer *r);

SDL_Texture  *SDL_CreateTexture(SDL_Renderer *r, uint32_t fmt, int access, int w, int h);
void          SDL_DestroyTexture(SDL_Texture *t);
int           SDL_UpdateTexture(SDL_Texture *t, const SDL_Rect *rect, const void *pixels, int pitch);

int           SDL_PixelFormatEnumToMasks(uint32_t fmt, int *bpp, uint32_t *rm, uint32_t *gm, uint32_t *bm, uint32_t *am);
SDL_Surface  *SDL_CreateRGBSurface(uint32_t flags, int w, int h, int depth, uint32_t rm, uint32_t gm, uint32_t bm, uint32_t am);
void          SDL_FreeSurface(SDL_Surface *s);
int           SDL_SetPaletteColors(SDL_Palette *pal, const SDL_Color *colors, int first, int ncolors);
int           SDL_BlitSurface(SDL_Surface *src, const SDL_Rect *sr, SDL_Surface *dst, SDL_Rect *dr);
int           SDL_FillRect(SDL_Surface *dst, const SDL_Rect *rect, uint32_t color);
uint32_t      SDL_MapRGBA(const SDL_PixelFormat *fmt, uint8_t r, uint8_t g, uint8_t b, uint8_t a);

int           SDL_PollEvent(SDL_Event *ev);
int           SDL_WaitEvent(SDL_Event *ev);
SDL_Keymod    SDL_GetModState(void);
uint32_t      SDL_GetMouseState(int *x, int *y);
uint32_t      SDL_GetRelativeMouseState(int *x, int *y);

int           SDL_NumJoysticks(void);
SDL_Joystick *SDL_JoystickOpen(int idx);
void          SDL_JoystickClose(SDL_Joystick *j);
void          SDL_JoystickUpdate(void);
int           SDL_JoystickNumButtons(SDL_Joystick *j);
int           SDL_JoystickNumHats(SDL_Joystick *j);
int16_t       SDL_JoystickGetAxis(SDL_Joystick *j, int axis);
uint8_t       SDL_JoystickGetButton(SDL_Joystick *j, int button);
uint8_t       SDL_JoystickGetHat(SDL_Joystick *j, int hat);

int           SDL_ShowSimpleMessageBox(uint32_t flags, const char *title, const char *msg, SDL_Window *w);

#ifdef __cplusplus
}
#endif

#endif
