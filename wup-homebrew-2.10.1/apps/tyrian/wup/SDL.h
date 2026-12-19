/* Minimal SDL2 shim header for OpenTyrian on Wii U GamePad (libwup). */
#pragma once
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "SDL_endian.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { SDL_FALSE = 0, SDL_TRUE = 1 } SDL_bool;

#define SDL_VERSION_ATLEAST(X, Y, Z) 0
#define SDL_PRINTF_VARARG_FUNC(fmtargnumber) __attribute__((format(printf, fmtargnumber, fmtargnumber + 1)))
#define SDL_PRINTF_FORMAT_STRING

#define SDL_INIT_TIMER    0x00000001u
#define SDL_INIT_AUDIO    0x00000010u
#define SDL_INIT_VIDEO    0x00000020u
#define SDL_INIT_JOYSTICK 0x00000200u
#define SDL_INIT_EVENTS   0x00004000u

#define SDL_DISABLE  0
#define SDL_ENABLE   1
#define SDL_IGNORE   0
#define SDL_RELEASED 0
#define SDL_PRESSED  1

#define SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE "SDL_MOUSE_RELATIVE_SYSTEM_SCALE"

/* ---- Video / Surfaces ---- */
typedef struct SDL_Color { Uint8 r, g, b, a; } SDL_Color;
typedef struct SDL_Palette { int ncolors; SDL_Color *colors; } SDL_Palette;
typedef struct SDL_Rect { int x, y, w, h; } SDL_Rect;
typedef struct SDL_PixelFormat {
    Uint32 format;
    SDL_Palette *palette;
    Uint8 BitsPerPixel;
    Uint8 BytesPerPixel;
} SDL_PixelFormat;

typedef struct SDL_Surface {
    Uint32 flags;
    SDL_PixelFormat *format;
    int w, h;
    int pitch;
    void *pixels;
    SDL_Rect clip_rect;
} SDL_Surface;

typedef void SDL_Window;
typedef void SDL_Renderer;
typedef void SDL_Texture;

#define SDL_PIXELFORMAT_RGB888 1
#define SDL_PIXELFORMAT_RGB565 2
#define SDL_TEXTUREACCESS_STREAMING 1
#define SDL_WINDOWPOS_CENTERED 0
#define SDL_WINDOW_RESIZABLE 0
#define SDL_WINDOW_HIDDEN 0
#define SDL_WINDOW_FULLSCREEN_DESKTOP 1
#define SDL_MUSTLOCK(S) (0)
#define SDL_MESSAGEBOX_ERROR 0x10

/* ---- Scancodes & Keycodes ---- */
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
    SDL_SCANCODE_BACKSLASH = 49,
    SDL_SCANCODE_SEMICOLON = 51,
    SDL_SCANCODE_APOSTROPHE = 52,
    SDL_SCANCODE_GRAVE = 53,
    SDL_SCANCODE_COMMA = 54,
    SDL_SCANCODE_PERIOD = 55,
    SDL_SCANCODE_SLASH = 56,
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
    SDL_SCANCODE_NUMLOCKCLEAR = 83,
    SDL_SCANCODE_KP_ENTER = 88,
    SDL_SCANCODE_KP_1 = 89, SDL_SCANCODE_KP_2, SDL_SCANCODE_KP_3,
    SDL_SCANCODE_KP_4, SDL_SCANCODE_KP_5, SDL_SCANCODE_KP_6,
    SDL_SCANCODE_KP_7, SDL_SCANCODE_KP_8, SDL_SCANCODE_KP_9, SDL_SCANCODE_KP_0,
    SDL_SCANCODE_LCTRL = 224,
    SDL_SCANCODE_LSHIFT = 225,
    SDL_SCANCODE_LALT = 226,
    SDL_SCANCODE_RCTRL = 228,
    SDL_SCANCODE_RSHIFT = 229,
    SDL_SCANCODE_RALT = 230,
    SDL_NUM_SCANCODES = 256
} SDL_Scancode;

typedef Sint32 SDL_Keycode;
#define SDLK_UNKNOWN      0
#define SDLK_RETURN       '\r'
#define SDLK_ESCAPE       27
#define SDLK_BACKSPACE    '\b'
#define SDLK_TAB          '\t'
#define SDLK_SPACE        ' '
#define SDLK_RIGHTBRACKET ']'
#define SDLK_d            'd'
#define SDLK_g            'g'
#define SDLK_l            'l'
#define SDLK_o            'o'
#define SDLK_r            'r'
#define SDLK_s            's'

typedef enum {
    KMOD_NONE  = 0x0000,
    KMOD_SHIFT = 0x0003,
    KMOD_CTRL  = 0x00C0,
    KMOD_ALT   = 0x0300,
    KMOD_GUI   = 0x0C00
} SDL_Keymod;

typedef struct SDL_Keysym {
    SDL_Scancode scancode;
    SDL_Keycode sym;
    Uint16 mod;
    Uint32 unused;
} SDL_Keysym;

/* ---- Events ---- */
#define SDL_BUTTON(X)       (1u << ((X) - 1))
#define SDL_BUTTON_LEFT     1
#define SDL_BUTTON_MIDDLE   2
#define SDL_BUTTON_RIGHT    3
#define SDL_BUTTON_LMASK    SDL_BUTTON(SDL_BUTTON_LEFT)
#define SDL_BUTTON_MMASK    SDL_BUTTON(SDL_BUTTON_MIDDLE)
#define SDL_BUTTON_RMASK    SDL_BUTTON(SDL_BUTTON_RIGHT)

#define SDL_HAT_CENTERED    0x00
#define SDL_HAT_UP          0x01
#define SDL_HAT_RIGHT       0x02
#define SDL_HAT_DOWN        0x04
#define SDL_HAT_LEFT        0x08

typedef enum {
    SDL_FIRSTEVENT = 0,
    SDL_QUIT = 0x100,
    SDL_WINDOWEVENT = 0x200,
    SDL_KEYDOWN = 0x300,
    SDL_KEYUP = 0x301,
    SDL_TEXTINPUT = 0x303,
    SDL_MOUSEMOTION = 0x400,
    SDL_MOUSEBUTTONDOWN = 0x401,
    SDL_MOUSEBUTTONUP = 0x402,
    SDL_JOYAXISMOTION = 0x600,
    SDL_JOYHATMOTION = 0x602,
    SDL_JOYBUTTONDOWN = 0x603,
    SDL_JOYBUTTONUP = 0x604
} SDL_EventType;

enum {
    SDL_WINDOWEVENT_RESIZED = 5,
    SDL_WINDOWEVENT_FOCUS_GAINED = 12,
    SDL_WINDOWEVENT_FOCUS_LOST = 13
};

typedef struct SDL_WindowEvent { Uint32 type; Uint8 event; } SDL_WindowEvent;
typedef struct SDL_KeyboardEvent { Uint32 type; Uint8 state; Uint8 repeat; SDL_Keysym keysym; } SDL_KeyboardEvent;
typedef struct SDL_TextInputEvent { Uint32 type; char text[32]; } SDL_TextInputEvent;
typedef struct SDL_MouseMotionEvent { Uint32 type; Uint32 state; Sint32 x, y, xrel, yrel; } SDL_MouseMotionEvent;
typedef struct SDL_MouseButtonEvent { Uint32 type; Uint8 button; Uint8 state; Sint32 x, y; } SDL_MouseButtonEvent;

typedef union SDL_Event {
    Uint32 type;
    SDL_WindowEvent window;
    SDL_KeyboardEvent key;
    SDL_TextInputEvent text;
    SDL_MouseMotionEvent motion;
    SDL_MouseButtonEvent button;
} SDL_Event;

/* ---- Audio ---- */
typedef Uint16 SDL_AudioFormat;
typedef Uint32 SDL_AudioDeviceID;
#define AUDIO_S8     0x8008
#define AUDIO_S16SYS 0x8010
#define SDL_AUDIO_ALLOW_FREQUENCY_CHANGE 1
#define SDL_AUDIO_ALLOW_SAMPLES_CHANGE   8

typedef void (*SDL_AudioCallback)(void *userdata, Uint8 *stream, int len);

typedef struct SDL_AudioSpec {
    int freq;
    SDL_AudioFormat format;
    Uint8 channels;
    Uint8 silence;
    Uint16 samples;
    Uint32 size;
    SDL_AudioCallback callback;
    void *userdata;
} SDL_AudioSpec;

typedef struct SDL_AudioCVT {
    int needed;
    SDL_AudioFormat src_format, dst_format;
    double rate_incr;
    Uint8 *buf;
    int len, len_cvt, len_mult;
    double len_ratio;
} SDL_AudioCVT;

/* ---- Joystick ---- */
typedef void SDL_Joystick;

/* ---- Logging ---- */
enum {
    SDL_LOG_CATEGORY_APPLICATION = 0
};
typedef enum {
    SDL_LOG_PRIORITY_VERBOSE = 1,
    SDL_LOG_PRIORITY_DEBUG,
    SDL_LOG_PRIORITY_INFO,
    SDL_LOG_PRIORITY_WARN,
    SDL_LOG_PRIORITY_ERROR,
    SDL_LOG_PRIORITY_CRITICAL
} SDL_LogPriority;

typedef void (*SDL_LogOutputFunction)(void *userdata, int category, SDL_LogPriority priority, const char *message);

/* ---- API Functions ---- */
int  SDL_Init(Uint32 flags);
int  SDL_InitSubSystem(Uint32 flags);
void SDL_QuitSubSystem(Uint32 flags);
void SDL_Quit(void);
const char *SDL_GetError(void);
SDL_bool SDL_SetHint(const char *name, const char *value);
char *SDL_GetBasePath(void);
void SDL_free(void *mem);
size_t SDL_strlcpy(char *dst, const char *src, size_t maxlen);

Uint32 SDL_GetTicks(void);
void   SDL_Delay(Uint32 ms);

SDL_Surface *SDL_CreateRGBSurface(Uint32 flags, int w, int h, int depth, Uint32 R, Uint32 G, Uint32 B, Uint32 A);
void         SDL_FreeSurface(SDL_Surface *surface);
int          SDL_FillRect(SDL_Surface *dst, const SDL_Rect *rect, Uint32 color);
int          SDL_BlitSurface(SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, SDL_Rect *dstrect);
Uint32       SDL_MapRGB(const SDL_PixelFormat *format, Uint8 r, Uint8 g, Uint8 b);
SDL_PixelFormat *SDL_AllocFormat(Uint32 pixel_format);
void         SDL_FreeFormat(SDL_PixelFormat *format);
const char  *SDL_GetPixelFormatName(Uint32 format);

int  SDL_GetNumVideoDisplays(void);
int  SDL_GetDisplayBounds(int displayIndex, SDL_Rect *rect);
SDL_Window   *SDL_CreateWindow(const char *title, int x, int y, int w, int h, Uint32 flags);
void          SDL_DestroyWindow(SDL_Window *window);
void          SDL_ShowWindow(SDL_Window *window);
void          SDL_GetWindowSize(SDL_Window *window, int *w, int *h);
void          SDL_SetWindowSize(SDL_Window *window, int w, int h);
void          SDL_SetWindowPosition(SDL_Window *window, int x, int y);
int           SDL_GetWindowDisplayIndex(SDL_Window *window);
int           SDL_SetWindowFullscreen(SDL_Window *window, Uint32 flags);
SDL_Renderer *SDL_CreateRenderer(SDL_Window *window, int index, Uint32 flags);
void          SDL_DestroyRenderer(SDL_Renderer *renderer);
int           SDL_SetRenderDrawColor(SDL_Renderer *renderer, Uint8 r, Uint8 g, Uint8 b, Uint8 a);
int           SDL_RenderClear(SDL_Renderer *renderer);
int           SDL_RenderCopy(SDL_Renderer *renderer, SDL_Texture *texture, const SDL_Rect *srcrect, const SDL_Rect *dstrect);
void          SDL_RenderPresent(SDL_Renderer *renderer);
int           SDL_RenderFlush(SDL_Renderer *renderer);
SDL_Texture  *SDL_CreateTexture(SDL_Renderer *renderer, Uint32 format, int access, int w, int h);
void          SDL_DestroyTexture(SDL_Texture *texture);
int           SDL_QueryTexture(SDL_Texture *texture, Uint32 *format, int *access, int *w, int *h);
int           SDL_ShowSimpleMessageBox(Uint32 flags, const char *title, const char *message, SDL_Window *window);

int  SDL_PollEvent(SDL_Event *event);
int  SDL_PushEvent(SDL_Event *event);
int  SDL_ShowCursor(int toggle);
int  SDL_SetRelativeMouseMode(SDL_bool enabled);
void SDL_StartTextInput(void);
void SDL_StopTextInput(void);
const char  *SDL_GetScancodeName(SDL_Scancode scancode);
SDL_Scancode SDL_GetScancodeFromName(const char *name);

int           SDL_NumJoysticks(void);
int           SDL_JoystickEventState(int state);
SDL_Joystick *SDL_JoystickOpen(int device_index);
void          SDL_JoystickClose(SDL_Joystick *joystick);
const char   *SDL_JoystickName(SDL_Joystick *joystick);
int           SDL_JoystickNumAxes(SDL_Joystick *joystick);
int           SDL_JoystickNumButtons(SDL_Joystick *joystick);
int           SDL_JoystickNumHats(SDL_Joystick *joystick);
void          SDL_JoystickUpdate(void);
Sint16        SDL_JoystickGetAxis(SDL_Joystick *joystick, int axis);
Uint8         SDL_JoystickGetButton(SDL_Joystick *joystick, int button);
Uint8         SDL_JoystickGetHat(SDL_Joystick *joystick, int hat);

SDL_AudioDeviceID SDL_OpenAudioDevice(const char *device, int iscapture, const SDL_AudioSpec *desired, SDL_AudioSpec *obtained, int allowed_changes);
void SDL_CloseAudioDevice(SDL_AudioDeviceID dev);
void SDL_PauseAudioDevice(SDL_AudioDeviceID dev, int pause_on);
void SDL_LockAudioDevice(SDL_AudioDeviceID dev);
void SDL_UnlockAudioDevice(SDL_AudioDeviceID dev);
int  SDL_BuildAudioCVT(SDL_AudioCVT *cvt, SDL_AudioFormat src_format, Uint8 src_channels, int src_rate, SDL_AudioFormat dst_format, Uint8 dst_channels, int dst_rate);
int  SDL_ConvertAudio(SDL_AudioCVT *cvt);

void SDL_LogSetPriority(int category, SDL_LogPriority priority);
void SDL_LogGetOutputFunction(SDL_LogOutputFunction *callback, void **userdata);
void SDL_Log(const char *fmt, ...);
void SDL_LogDebug(int category, const char *fmt, ...);
void SDL_LogWarn(int category, const char *fmt, ...);
void SDL_LogError(int category, const char *fmt, ...);

#ifdef __cplusplus
}
#endif
