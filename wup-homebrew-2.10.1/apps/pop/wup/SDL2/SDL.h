/* Minimal SDL2 shim header for Prince of Persia (SDLPoP) on Wii U GamePad (libwup). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

typedef uint8_t  Uint8;
typedef int8_t   Sint8;
typedef uint16_t Uint16;
typedef int16_t  Sint16;
typedef uint32_t Uint32;
typedef int32_t  Sint32;
typedef uint64_t Uint64;
typedef int64_t  Sint64;

typedef enum { SDL_FALSE = 0, SDL_TRUE = 1 } SDL_bool;

#define SDL_LIL_ENDIAN 1234
#define SDL_BIG_ENDIAN 4321
#define SDL_BYTEORDER  SDL_LIL_ENDIAN

#define SDL_MAJOR_VERSION 2
#define SDL_MINOR_VERSION 0
#define SDL_PATCHLEVEL    20
#define SDL_VERSIONNUM(X, Y, Z) ((X)*1000 + (Y)*100 + (Z))
#define SDL_COMPILEDVERSION SDL_VERSIONNUM(SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_PATCHLEVEL)
#define SDL_VERSION_ATLEAST(X, Y, Z) (SDL_COMPILEDVERSION >= SDL_VERSIONNUM(X, Y, Z))

#define SDL_COMPILE_TIME_ASSERT(name, x) typedef int SDL_compile_time_assert_##name[(x) * 2 - 1]

typedef struct SDL_version { Uint8 major, minor, patch; } SDL_version;
#define SDL_VERSION(x) do { (x)->major = 2; (x)->minor = 0; (x)->patch = 20; } while (0)
static inline void SDL_GetVersion(SDL_version *ver) { if (ver) SDL_VERSION(ver); }

static inline Uint16 SDL_SwapLE16(Uint16 x) { return x; }
static inline Uint32 SDL_SwapLE32(Uint32 x) { return x; }
static inline Uint16 SDL_SwapBE16(Uint16 x) { return (Uint16)((x >> 8) | (x << 8)); }
static inline Uint32 SDL_SwapBE32(Uint32 x) {
    return ((x >> 24) & 0xFFu) | ((x >> 8) & 0xFF00u) | ((x << 8) & 0xFF0000u) | ((x << 24) & 0xFF000000u);
}

#define SDL_free   free
#define SDL_memset memset
#define SDL_strlen strlen
#ifndef alloca
#define alloca     __builtin_alloca
#endif

#define SDL_INIT_TIMER          0x00000001u
#define SDL_INIT_AUDIO          0x00000010u
#define SDL_INIT_VIDEO          0x00000020u
#define SDL_INIT_JOYSTICK       0x00000200u
#define SDL_INIT_HAPTIC         0x00001000u
#define SDL_INIT_GAMECONTROLLER 0x00002000u
#define SDL_INIT_EVENTS         0x00004000u
#define SDL_INIT_NOPARACHUTE    0x00100000u

#define SDL_WINDOWPOS_UNDEFINED 0x1FFF0000
#define SDL_WINDOWPOS_CENTERED  0x2FFF0000
#define SDL_WINDOW_FULLSCREEN         0x00000001u
#define SDL_WINDOW_SHOWN              0x00000004u
#define SDL_WINDOW_RESIZABLE          0x00000020u
#define SDL_WINDOW_FULLSCREEN_DESKTOP 0x00001001u
#define SDL_WINDOW_ALLOW_HIGHDPI      0x00002000u

#define SDL_RENDERER_SOFTWARE      0x01u
#define SDL_RENDERER_ACCELERATED   0x02u
#define SDL_RENDERER_PRESENTVSYNC  0x04u
#define SDL_RENDERER_TARGETTEXTURE 0x08u

#define SDL_TEXTUREACCESS_STATIC    0
#define SDL_TEXTUREACCESS_STREAMING 1
#define SDL_TEXTUREACCESS_TARGET    2

#define SDL_PIXELFORMAT_INDEX8   0x11100801u
#define SDL_PIXELFORMAT_RGB24    0x17101803u
#define SDL_PIXELFORMAT_BGR24    0x17401803u
#define SDL_PIXELFORMAT_RGB888   0x16161804u
#define SDL_PIXELFORMAT_RGBA8888 0x16462004u
#define SDL_PIXELFORMAT_ABGR8888 0x16762004u
#define SDL_PIXELFORMAT_ARGB8888 0x16362004u
#define SDL_ISPIXELFORMAT_INDEXED(fmt) ((fmt) == SDL_PIXELFORMAT_INDEX8)

#define SDL_ALPHA_TRANSPARENT 0
#define SDL_ALPHA_OPAQUE      255

#define SDL_HINT_RENDER_SCALE_QUALITY "SDL_RENDER_SCALE_QUALITY"
#define SDL_HINT_RENDER_VSYNC         "SDL_RENDER_VSYNC"
#define SDL_HINT_WINDOWS_DISABLE_THREAD_NAMING "SDL_WINDOWS_DISABLE_THREAD_NAMING"
#define SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS "SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS"

#define SDL_MESSAGEBOX_ERROR       0x10u
#define SDL_MESSAGEBOX_WARNING     0x20u
#define SDL_MESSAGEBOX_INFORMATION 0x40u

typedef enum {
    SDL_BLENDMODE_NONE  = 0x00,
    SDL_BLENDMODE_BLEND = 0x01,
    SDL_BLENDMODE_ADD   = 0x02,
    SDL_BLENDMODE_MOD   = 0x04
} SDL_BlendMode;

typedef struct SDL_Color { Uint8 r, g, b, a; } SDL_Color;
typedef struct SDL_Palette { int ncolors; SDL_Color *colors; Uint32 version; int refcount; } SDL_Palette;
typedef struct SDL_Rect { int x, y, w, h; } SDL_Rect;
typedef struct SDL_Point { int x, y; } SDL_Point;

typedef struct SDL_PixelFormat {
    Uint32 format;
    SDL_Palette *palette;
    Uint8  BitsPerPixel;
    Uint8  BytesPerPixel;
    Uint32 Rmask, Gmask, Bmask, Amask;
    Uint8  Rloss, Gloss, Bloss, Aloss;
    Uint8  Rshift, Gshift, Bshift, Ashift;
    int    refcount;
    Uint32 colorkey;
    Uint8  alpha;
} SDL_PixelFormat;

typedef struct SDL_Surface {
    Uint32 flags;
    SDL_PixelFormat *format;
    int w, h;
    int pitch;
    void *pixels;
    void *userdata;
    int locked;
    SDL_Rect clip_rect;
    int refcount;
    SDL_bool has_colorkey;
    Uint32 colorkey;
    Uint8 alpha_mod;
    SDL_BlendMode blend_mode;
} SDL_Surface;

typedef struct SDL_Window   SDL_Window;
typedef struct SDL_Renderer SDL_Renderer;
typedef struct SDL_Texture  SDL_Texture;
typedef struct SDL_RendererInfo {
    const char *name;
    Uint32 flags;
    Uint32 num_texture_formats;
    Uint32 texture_formats[16];
    int max_texture_width;
    int max_texture_height;
} SDL_RendererInfo;

/* ---- RWops ---- */
#define RW_SEEK_SET 0
#define RW_SEEK_CUR 1
#define RW_SEEK_END 2

typedef struct SDL_RWops {
    const uint8_t *mem;
    uint8_t       *wmem;
    size_t         size;
    size_t         pos;
    FILE          *fp;
    int            autoclose;
} SDL_RWops;

SDL_RWops *SDL_RWFromConstMem(const void *mem, int size);
SDL_RWops *SDL_RWFromMem(void *mem, int size);
SDL_RWops *SDL_RWFromFile(const char *file, const char *mode);
size_t     SDL_RWread(SDL_RWops *ctx, void *ptr, size_t size, size_t maxnum);
size_t     SDL_RWwrite(SDL_RWops *ctx, const void *ptr, size_t size, size_t num);
Sint64     SDL_RWtell(SDL_RWops *ctx);
int        SDL_RWclose(SDL_RWops *ctx);

/* ---- Scancodes & Keycodes ---- */
typedef enum {
    SDL_SCANCODE_UNKNOWN = 0,
    SDL_SCANCODE_A = 4, SDL_SCANCODE_B, SDL_SCANCODE_C, SDL_SCANCODE_D, SDL_SCANCODE_E,
    SDL_SCANCODE_F, SDL_SCANCODE_G, SDL_SCANCODE_H, SDL_SCANCODE_I, SDL_SCANCODE_J,
    SDL_SCANCODE_K, SDL_SCANCODE_L, SDL_SCANCODE_M, SDL_SCANCODE_N, SDL_SCANCODE_O,
    SDL_SCANCODE_P, SDL_SCANCODE_Q, SDL_SCANCODE_R, SDL_SCANCODE_S, SDL_SCANCODE_T,
    SDL_SCANCODE_U, SDL_SCANCODE_V, SDL_SCANCODE_W, SDL_SCANCODE_X, SDL_SCANCODE_Y, SDL_SCANCODE_Z,
    SDL_SCANCODE_1 = 30, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_5,
    SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0,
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
    SDL_SCANCODE_PRINTSCREEN = 70,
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
    SDL_SCANCODE_KP_DIVIDE = 84,
    SDL_SCANCODE_KP_MULTIPLY = 85,
    SDL_SCANCODE_KP_MINUS = 86,
    SDL_SCANCODE_KP_PLUS = 87,
    SDL_SCANCODE_KP_ENTER = 88,
    SDL_SCANCODE_KP_1 = 89, SDL_SCANCODE_KP_2, SDL_SCANCODE_KP_3, SDL_SCANCODE_KP_4,
    SDL_SCANCODE_KP_5, SDL_SCANCODE_KP_6, SDL_SCANCODE_KP_7, SDL_SCANCODE_KP_8,
    SDL_SCANCODE_KP_9, SDL_SCANCODE_KP_0, SDL_SCANCODE_KP_PERIOD,
    SDL_SCANCODE_APPLICATION = 101,
    SDL_SCANCODE_MUTE = 127,
    SDL_SCANCODE_VOLUMEUP = 128,
    SDL_SCANCODE_VOLUMEDOWN = 129,
    SDL_SCANCODE_CLEAR = 156,
    SDL_SCANCODE_LCTRL = 224,
    SDL_SCANCODE_LSHIFT = 225,
    SDL_SCANCODE_LALT = 226,
    SDL_SCANCODE_LGUI = 227,
    SDL_SCANCODE_RCTRL = 228,
    SDL_SCANCODE_RSHIFT = 229,
    SDL_SCANCODE_RALT = 230,
    SDL_SCANCODE_RGUI = 231,
    SDL_SCANCODE_AUDIOMUTE = 262,
    SDL_NUM_SCANCODES = 512
} SDL_Scancode;

typedef Sint32 SDL_Keycode;
#define SDLK_SCANCODE_MASK (1 << 30)
#define SDL_SCANCODE_TO_KEYCODE(X) ((X) | SDLK_SCANCODE_MASK)
#define SDLK_UNKNOWN    0
#define SDLK_RETURN     '\r'
#define SDLK_ESCAPE     '\033'
#define SDLK_BACKSPACE  '\b'
#define SDLK_TAB        '\t'
#define SDLK_SPACE      ' '
#define SDLK_MINUS      '-'
#define SDLK_EQUALS     '='
#define SDLK_PLUS       '+'
#define SDLK_0 '0'
#define SDLK_1 '1'
#define SDLK_2 '2'
#define SDLK_3 '3'
#define SDLK_4 '4'
#define SDLK_5 '5'
#define SDLK_6 '6'
#define SDLK_7 '7'
#define SDLK_8 '8'
#define SDLK_9 '9'
#define SDLK_a 'a'
#define SDLK_b 'b'
#define SDLK_c 'c'
#define SDLK_d 'd'
#define SDLK_e 'e'
#define SDLK_f 'f'
#define SDLK_g 'g'
#define SDLK_h 'h'
#define SDLK_i 'i'
#define SDLK_j 'j'
#define SDLK_k 'k'
#define SDLK_l 'l'
#define SDLK_m 'm'
#define SDLK_n 'n'
#define SDLK_o 'o'
#define SDLK_p 'p'
#define SDLK_q 'q'
#define SDLK_r 'r'
#define SDLK_s 's'
#define SDLK_t 't'
#define SDLK_u 'u'
#define SDLK_v 'v'
#define SDLK_w 'w'
#define SDLK_x 'x'
#define SDLK_y 'y'
#define SDLK_z 'z'
#define SDLK_DELETE     127
#define SDLK_UP         SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_UP)
#define SDLK_DOWN       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_DOWN)
#define SDLK_LEFT       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_LEFT)
#define SDLK_RIGHT      SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_RIGHT)
#define SDLK_F1         SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_F1)
#define SDLK_F2         SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_F2)
#define SDLK_F3         SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_F3)
#define SDLK_F4         SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_F4)
#define SDLK_F5         SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_F5)
#define SDLK_F6         SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_F6)
#define SDLK_F7         SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_F7)
#define SDLK_F8         SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_F8)
#define SDLK_F9         SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_F9)
#define SDLK_F10        SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_F10)
#define SDLK_F11        SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_F11)
#define SDLK_F12        SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_F12)
#define SDLK_LSHIFT     SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_LSHIFT)
#define SDLK_RSHIFT     SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_RSHIFT)
#define SDLK_LCTRL      SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_LCTRL)
#define SDLK_RCTRL      SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_RCTRL)
#define SDLK_LALT       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_LALT)
#define SDLK_RALT       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_RALT)
#define SDLK_KP_ENTER   SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_ENTER)
#define SDLK_KP_PLUS    SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_PLUS)
#define SDLK_KP_MINUS   SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_MINUS)
#define SDLK_KP_0       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_0)
#define SDLK_KP_1       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_1)
#define SDLK_KP_2       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_2)
#define SDLK_KP_3       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_3)
#define SDLK_KP_4       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_4)
#define SDLK_KP_5       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_5)
#define SDLK_KP_6       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_6)
#define SDLK_KP_7       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_7)
#define SDLK_KP_8       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_8)
#define SDLK_KP_9       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_KP_9)
#define SDLK_HOME       SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_HOME)
#define SDLK_END        SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_END)
#define SDLK_PAGEUP     SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_PAGEUP)
#define SDLK_PAGEDOWN   SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_PAGEDOWN)
#define SDLK_INSERT     SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_INSERT)
#define SDLK_PAUSE      SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_PAUSE)
#define SDLK_CLEAR      SDL_SCANCODE_TO_KEYCODE(SDL_SCANCODE_CLEAR)

typedef enum {
    KMOD_NONE   = 0x0000,
    KMOD_LSHIFT = 0x0001, KMOD_RSHIFT = 0x0002, KMOD_SHIFT = 0x0003,
    KMOD_LCTRL  = 0x0040, KMOD_RCTRL  = 0x0080, KMOD_CTRL  = 0x00C0,
    KMOD_LALT   = 0x0100, KMOD_RALT   = 0x0200, KMOD_ALT   = 0x0300,
    KMOD_LGUI   = 0x0400, KMOD_RGUI   = 0x0800, KMOD_GUI   = 0x0C00,
    KMOD_NUM    = 0x1000, KMOD_CAPS   = 0x2000
} SDL_Keymod;

typedef struct SDL_Keysym {
    SDL_Scancode scancode;
    SDL_Keycode  sym;
    Uint16       mod;
    Uint32       unused;
} SDL_Keysym;

/* ---- GameController / Joystick / Haptic stubs ---- */
typedef void SDL_GameController;
typedef void SDL_Joystick;
typedef void SDL_Haptic;
typedef Sint32 SDL_JoystickID;

typedef enum {
    SDL_CONTROLLER_AXIS_INVALID = -1,
    SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY,
    SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY,
    SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_CONTROLLER_AXIS_TRIGGERRIGHT,
    SDL_CONTROLLER_AXIS_MAX
} SDL_GameControllerAxis;

typedef enum {
    SDL_CONTROLLER_BUTTON_INVALID = -1,
    SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
    SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_GUIDE, SDL_CONTROLLER_BUTTON_START,
    SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK,
    SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
    SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
    SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
    SDL_CONTROLLER_BUTTON_MAX
} SDL_GameControllerButton;

#define SDL_HAT_CENTERED 0x00
#define SDL_HAT_UP       0x01
#define SDL_HAT_RIGHT    0x02
#define SDL_HAT_DOWN     0x04
#define SDL_HAT_LEFT     0x08
#define SDL_HAT_RIGHTUP   (SDL_HAT_RIGHT|SDL_HAT_UP)
#define SDL_HAT_RIGHTDOWN (SDL_HAT_RIGHT|SDL_HAT_DOWN)
#define SDL_HAT_LEFTUP    (SDL_HAT_LEFT|SDL_HAT_UP)
#define SDL_HAT_LEFTDOWN  (SDL_HAT_LEFT|SDL_HAT_DOWN)

/* ---- Events ---- */
#define SDL_RELEASED 0
#define SDL_PRESSED  1
#define SDL_BUTTON(X) (1u << ((X) - 1))
#define SDL_BUTTON_LEFT   1
#define SDL_BUTTON_MIDDLE 2
#define SDL_BUTTON_RIGHT  3
#define SDL_BUTTON_X1     4
#define SDL_BUTTON_X2     5

typedef enum {
    SDL_FIRSTEVENT = 0,
    SDL_QUIT = 0x100,
    SDL_WINDOWEVENT = 0x200,
    SDL_KEYDOWN = 0x300,
    SDL_KEYUP,
    SDL_TEXTEDITING,
    SDL_TEXTINPUT,
    SDL_MOUSEMOTION = 0x400,
    SDL_MOUSEBUTTONDOWN,
    SDL_MOUSEBUTTONUP,
    SDL_MOUSEWHEEL,
    SDL_JOYAXISMOTION = 0x600,
    SDL_JOYHATMOTION = 0x602,
    SDL_JOYBUTTONDOWN = 0x603,
    SDL_JOYBUTTONUP = 0x604,
    SDL_JOYDEVICEADDED = 0x605,
    SDL_JOYDEVICEREMOVED = 0x606,
    SDL_CONTROLLERAXISMOTION = 0x650,
    SDL_CONTROLLERBUTTONDOWN,
    SDL_CONTROLLERBUTTONUP,
    SDL_CONTROLLERDEVICEADDED,
    SDL_CONTROLLERDEVICEREMOVED,
    SDL_USEREVENT = 0x8000
} SDL_EventType;

#define SDL_WINDOWEVENT_EXPOSED 3
#define SDL_WINDOWEVENT_RESIZED 5
#define SDL_WINDOWEVENT_SIZE_CHANGED 6
#define SDL_WINDOWEVENT_FOCUS_GAINED 12
#define SDL_WINDOWEVENT_FOCUS_LOST 13

typedef struct SDL_WindowEvent { Uint32 type, timestamp, windowID; Uint8 event; Sint32 data1, data2; } SDL_WindowEvent;
typedef struct SDL_KeyboardEvent { Uint32 type, timestamp, windowID; Uint8 state, repeat; SDL_Keysym keysym; } SDL_KeyboardEvent;
typedef struct SDL_TextInputEvent { Uint32 type, timestamp, windowID; char text[32]; } SDL_TextInputEvent;
typedef struct SDL_MouseMotionEvent { Uint32 type, timestamp, windowID, which, state; Sint32 x, y, xrel, yrel; } SDL_MouseMotionEvent;
typedef struct SDL_MouseButtonEvent { Uint32 type, timestamp, windowID, which; Uint8 button, state, clicks; Sint32 x, y; } SDL_MouseButtonEvent;
typedef struct SDL_MouseWheelEvent  { Uint32 type, timestamp, windowID, which; Sint32 x, y; Uint32 direction; } SDL_MouseWheelEvent;
typedef struct SDL_JoyAxisEvent { Uint32 type, timestamp; SDL_JoystickID which; Uint8 axis; Sint16 value; } SDL_JoyAxisEvent;
typedef struct SDL_JoyHatEvent { Uint32 type, timestamp; SDL_JoystickID which; Uint8 hat, value; } SDL_JoyHatEvent;
typedef struct SDL_JoyButtonEvent { Uint32 type, timestamp; SDL_JoystickID which; Uint8 button, state; } SDL_JoyButtonEvent;
typedef struct SDL_JoyDeviceEvent { Uint32 type, timestamp; Sint32 which; } SDL_JoyDeviceEvent;
typedef struct SDL_ControllerAxisEvent { Uint32 type, timestamp; SDL_JoystickID which; Uint8 axis; Sint16 value; } SDL_ControllerAxisEvent;
typedef struct SDL_ControllerButtonEvent { Uint32 type, timestamp; SDL_JoystickID which; Uint8 button, state; } SDL_ControllerButtonEvent;
typedef struct SDL_ControllerDeviceEvent { Uint32 type, timestamp; Sint32 which; } SDL_ControllerDeviceEvent;
typedef struct SDL_UserEvent { Uint32 type, timestamp, windowID; Sint32 code; void *data1, *data2; } SDL_UserEvent;

typedef union SDL_Event {
    Uint32 type;
    SDL_WindowEvent window;
    SDL_KeyboardEvent key;
    SDL_TextInputEvent text;
    SDL_MouseMotionEvent motion;
    SDL_MouseButtonEvent button;
    SDL_MouseWheelEvent  wheel;
    SDL_JoyAxisEvent jaxis;
    SDL_JoyHatEvent jhat;
    SDL_JoyButtonEvent jbutton;
    SDL_JoyDeviceEvent jdevice;
    SDL_ControllerAxisEvent caxis;
    SDL_ControllerButtonEvent cbutton;
    SDL_ControllerDeviceEvent cdevice;
    SDL_UserEvent user;
} SDL_Event;

/* ---- Audio ---- */
typedef Uint16 SDL_AudioFormat;
#define AUDIO_U8     0x0008
#define AUDIO_S8     0x8008
#define AUDIO_U16LSB 0x0010
#define AUDIO_S16LSB 0x8010
#define AUDIO_U16MSB 0x1010
#define AUDIO_S16MSB 0x9010
#define AUDIO_U16SYS AUDIO_U16LSB
#define AUDIO_S16SYS AUDIO_S16LSB
#define SDL_AUDIO_BITSIZE(x)    ((x) & 0xFF)
#define SDL_AUDIO_ISSIGNED(x)   (((x) & 0x8000) != 0)
#define SDL_AUDIO_ISUNSIGNED(x) (!SDL_AUDIO_ISSIGNED(x))

typedef enum { SDL_AUDIO_STOPPED = 0, SDL_AUDIO_PLAYING, SDL_AUDIO_PAUSED } SDL_AudioStatus;
typedef void (*SDL_AudioCallback)(void *userdata, Uint8 *stream, int len);

typedef struct SDL_AudioSpec {
    int freq;
    SDL_AudioFormat format;
    Uint8 channels;
    Uint8 silence;
    Uint16 samples;
    Uint16 padding;
    Uint32 size;
    SDL_AudioCallback callback;
    void *userdata;
} SDL_AudioSpec;

typedef struct SDL_AudioCVT {
    int needed;
    SDL_AudioFormat src_format;
    SDL_AudioFormat dst_format;
    double rate_incr;
    Uint8 *buf;
    int len;
    int len_cvt;
    int len_mult;
    double len_ratio;
    int src_channels;
    int dst_channels;
    int src_rate;
    int dst_rate;
} SDL_AudioCVT;

/* ---- Timers ---- */
typedef int SDL_TimerID;
typedef Uint32 (*SDL_TimerCallback)(Uint32 interval, void *param);

/* ---- API ---- */
int  SDL_Init(Uint32 flags);
int  SDL_InitSubSystem(Uint32 flags);
void SDL_Quit(void);
const char *SDL_GetError(void);

Uint32 SDL_GetTicks(void);
void   SDL_Delay(Uint32 ms);
Uint64 SDL_GetPerformanceCounter(void);
Uint64 SDL_GetPerformanceFrequency(void);
SDL_TimerID SDL_AddTimer(Uint32 interval, SDL_TimerCallback callback, void *param);
SDL_bool    SDL_RemoveTimer(SDL_TimerID id);

SDL_Window   *SDL_CreateWindow(const char *title, int x, int y, int w, int h, Uint32 flags);
void          SDL_SetWindowTitle(SDL_Window *w, const char *title);
void          SDL_SetWindowIcon(SDL_Window *w, SDL_Surface *icon);
Uint32        SDL_GetWindowFlags(SDL_Window *w);
void          SDL_GetWindowSize(SDL_Window *w, int *wi, int *he);
int           SDL_SetWindowFullscreen(SDL_Window *w, Uint32 flags);
void          SDL_GL_GetDrawableSize(SDL_Window *w, int *wi, int *he);
int           SDL_ShowSimpleMessageBox(Uint32 flags, const char *title, const char *msg, SDL_Window *w);
SDL_bool      SDL_SetHint(const char *name, const char *value);
int           SDL_ShowCursor(int toggle);
#define SDL_DISABLE 0
#define SDL_ENABLE  1
#define SDL_QUERY  -1

SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int index, Uint32 flags);
int           SDL_GetRendererInfo(SDL_Renderer *r, SDL_RendererInfo *info);
int           SDL_GetRendererOutputSize(SDL_Renderer *r, int *w, int *h);
int           SDL_RenderSetLogicalSize(SDL_Renderer *r, int w, int h);
void          SDL_RenderGetLogicalSize(SDL_Renderer *r, int *w, int *h);
int           SDL_RenderSetIntegerScale(SDL_Renderer *r, SDL_bool enable);
void          SDL_RenderGetScale(SDL_Renderer *r, float *sx, float *sy);
void          SDL_RenderGetViewport(SDL_Renderer *r, SDL_Rect *rect);
int           SDL_SetRenderTarget(SDL_Renderer *r, SDL_Texture *t);
int           SDL_RenderClear(SDL_Renderer *r);
int           SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *sr, const SDL_Rect *dr);
void          SDL_RenderPresent(SDL_Renderer *r);

SDL_Texture  *SDL_CreateTexture(SDL_Renderer *r, Uint32 format, int access, int w, int h);
int           SDL_UpdateTexture(SDL_Texture *t, const SDL_Rect *rect, const void *pixels, int pitch);

SDL_Surface  *SDL_CreateRGBSurface(Uint32 flags, int w, int h, int depth, Uint32 R, Uint32 G, Uint32 B, Uint32 A);
void          SDL_FreeSurface(SDL_Surface *s);
int           SDL_LockSurface(SDL_Surface *s);
void          SDL_UnlockSurface(SDL_Surface *s);
int           SDL_SetPaletteColors(SDL_Palette *p, const SDL_Color *colors, int firstcolor, int ncolors);
int           SDL_SetSurfacePalette(SDL_Surface *s, SDL_Palette *p);
int           SDL_SetColorKey(SDL_Surface *s, int flag, Uint32 key);
int           SDL_SetSurfaceAlphaMod(SDL_Surface *s, Uint8 alpha);
int           SDL_SetSurfaceBlendMode(SDL_Surface *s, SDL_BlendMode mode);
SDL_bool      SDL_SetClipRect(SDL_Surface *s, const SDL_Rect *rect);
int           SDL_FillRect(SDL_Surface *dst, const SDL_Rect *rect, Uint32 color);
int           SDL_BlitSurface(SDL_Surface *src, const SDL_Rect *sr, SDL_Surface *dst, SDL_Rect *dr);
int           SDL_BlitScaled(SDL_Surface *src, const SDL_Rect *sr, SDL_Surface *dst, SDL_Rect *dr);
SDL_Surface  *SDL_ConvertSurface(SDL_Surface *src, const SDL_PixelFormat *fmt, Uint32 flags);
SDL_Surface  *SDL_ConvertSurfaceFormat(SDL_Surface *src, Uint32 pixel_format, Uint32 flags);
Uint32        SDL_MapRGB(const SDL_PixelFormat *fmt, Uint8 r, Uint8 g, Uint8 b);
Uint32        SDL_MapRGBA(const SDL_PixelFormat *fmt, Uint8 r, Uint8 g, Uint8 b, Uint8 a);
const char   *SDL_GetPixelFormatName(Uint32 format);

int          SDL_PollEvent(SDL_Event *ev);
int          SDL_PushEvent(SDL_Event *ev);
const Uint8 *SDL_GetKeyboardState(int *numkeys);
const char  *SDL_GetScancodeName(SDL_Scancode sc);
Uint32       SDL_GetMouseState(int *x, int *y);
void         SDL_StartTextInput(void);
void         SDL_StopTextInput(void);
void         SDL_SetTextInputRect(SDL_Rect *rect);

int                 SDL_NumJoysticks(void);
SDL_Joystick       *SDL_JoystickOpen(int device_index);
int                 SDL_JoystickRumble(SDL_Joystick *j, Uint16 lo, Uint16 hi, Uint32 dur_ms);
SDL_bool            SDL_IsGameController(int idx);
SDL_GameController *SDL_GameControllerOpen(int idx);
void                SDL_GameControllerClose(SDL_GameController *gc);
SDL_GameController *SDL_GameControllerFromInstanceID(SDL_JoystickID id);
int                 SDL_GameControllerAddMappingsFromFile(const char *file);
int                 SDL_GameControllerRumble(SDL_GameController *gc, Uint16 lo, Uint16 hi, Uint32 dur_ms);
SDL_Haptic         *SDL_HapticOpen(int device_index);
int                 SDL_HapticRumbleInit(SDL_Haptic *h);
int                 SDL_HapticRumblePlay(SDL_Haptic *h, float strength, Uint32 length);

int             SDL_OpenAudio(SDL_AudioSpec *desired, SDL_AudioSpec *obtained);
void            SDL_CloseAudio(void);
void            SDL_PauseAudio(int pause_on);
void            SDL_LockAudio(void);
void            SDL_UnlockAudio(void);
SDL_AudioStatus SDL_GetAudioStatus(void);
int             SDL_BuildAudioCVT(SDL_AudioCVT *cvt, SDL_AudioFormat sf, Uint8 sc, int sr,
                                  SDL_AudioFormat df, Uint8 dc, int dr);
int             SDL_ConvertAudio(SDL_AudioCVT *cvt);
