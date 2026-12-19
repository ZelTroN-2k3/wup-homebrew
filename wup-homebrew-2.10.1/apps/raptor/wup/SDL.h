#ifndef WUP_RAPTOR_SDL_H
#define WUP_RAPTOR_SDL_H

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  Uint8;
typedef int8_t   Sint8;
typedef uint16_t Uint16;
typedef int16_t  Sint16;
typedef uint32_t Uint32;
typedef int32_t  Sint32;
typedef int64_t  Sint64;

#define SDL_LIL_ENDIAN 1234
#define SDL_BIG_ENDIAN 4321
#define SDL_BYTEORDER  SDL_LIL_ENDIAN

#define SDL_VERSION_ATLEAST(X, Y, Z) (1)

#define SDL_INIT_TIMER          0x00000001u
#define SDL_INIT_AUDIO          0x00000010u
#define SDL_INIT_VIDEO          0x00000020u
#define SDL_INIT_JOYSTICK       0x00000200u
#define SDL_INIT_GAMECONTROLLER 0x00002000u

#define SDL_HINT_WINDOWS_DISABLE_THREAD_NAMING "WUP_NO_THRN"
#define SDL_HINT_ORIENTATIONS                  "WUP_ORIENT"

#define SDL_MESSAGEBOX_ERROR 0x00000010u
#define SDL_MIX_MAXVOLUME    128

#define AUDIO_S16LSB 0x8010
#define AUDIO_S16SYS AUDIO_S16LSB
#define SDL_AUDIO_ALLOW_FREQUENCY_CHANGE 0x00000001

#define SDL_BUTTON_LEFT   1
#define SDL_BUTTON_MIDDLE 2
#define SDL_BUTTON_RIGHT  3
#define SDL_TOUCH_MOUSEID ((Uint32)-1)

#define RW_SEEK_SET 0
#define RW_SEEK_CUR 1
#define RW_SEEK_END 2

typedef Uint32 SDL_AudioDeviceID;
typedef Uint16 SDL_AudioFormat;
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

typedef struct SDL_GameController { int dummy; } SDL_GameController;
typedef struct SDL_RWops { void *fp; } SDL_RWops;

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
    SDL_SCANCODE_F1 = 58, SDL_SCANCODE_F2, SDL_SCANCODE_F3, SDL_SCANCODE_F4,
    SDL_SCANCODE_F5, SDL_SCANCODE_F6, SDL_SCANCODE_F7, SDL_SCANCODE_F8,
    SDL_SCANCODE_F9, SDL_SCANCODE_F10, SDL_SCANCODE_F11, SDL_SCANCODE_F12,
    SDL_SCANCODE_RIGHT = 79,
    SDL_SCANCODE_LEFT = 80,
    SDL_SCANCODE_DOWN = 81,
    SDL_SCANCODE_UP = 82,
    SDL_SCANCODE_LCTRL = 224,
    SDL_SCANCODE_LSHIFT = 225,
    SDL_SCANCODE_LALT = 226,
    SDL_SCANCODE_RCTRL = 228,
    SDL_SCANCODE_RSHIFT = 229,
    SDL_SCANCODE_RALT = 230,
    SDL_SCANCODE_AC_BACK = 270
} SDL_Scancode;

typedef enum {
    SDL_CONTROLLER_AXIS_INVALID = -1,
    SDL_CONTROLLER_AXIS_LEFTX = 0,
    SDL_CONTROLLER_AXIS_LEFTY,
    SDL_CONTROLLER_AXIS_RIGHTX,
    SDL_CONTROLLER_AXIS_RIGHTY,
    SDL_CONTROLLER_AXIS_TRIGGERLEFT,
    SDL_CONTROLLER_AXIS_TRIGGERRIGHT,
    SDL_CONTROLLER_AXIS_MAX
} SDL_GameControllerAxis;

typedef enum {
    SDL_CONTROLLER_BUTTON_INVALID = -1,
    SDL_CONTROLLER_BUTTON_A = 0,
    SDL_CONTROLLER_BUTTON_B,
    SDL_CONTROLLER_BUTTON_X,
    SDL_CONTROLLER_BUTTON_Y,
    SDL_CONTROLLER_BUTTON_BACK,
    SDL_CONTROLLER_BUTTON_GUIDE,
    SDL_CONTROLLER_BUTTON_START,
    SDL_CONTROLLER_BUTTON_LEFTSTICK,
    SDL_CONTROLLER_BUTTON_RIGHTSTICK,
    SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
    SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
    SDL_CONTROLLER_BUTTON_DPAD_UP,
    SDL_CONTROLLER_BUTTON_DPAD_DOWN,
    SDL_CONTROLLER_BUTTON_DPAD_LEFT,
    SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
    SDL_CONTROLLER_BUTTON_MAX
} SDL_GameControllerButton;

typedef enum {
    SDL_QUIT = 0x100,
    SDL_KEYDOWN = 0x300,
    SDL_KEYUP = 0x301,
    SDL_MOUSEBUTTONDOWN = 0x401,
    SDL_MOUSEBUTTONUP = 0x402,
    SDL_CONTROLLERBUTTONDOWN = 0x651,
    SDL_CONTROLLERBUTTONUP = 0x652,
    SDL_FINGERDOWN = 0x700,
    SDL_FINGERUP = 0x701
} SDL_EventType;

typedef struct SDL_Keysym {
    SDL_Scancode scancode;
    Sint32 sym;
    Uint16 mod;
} SDL_Keysym;

typedef struct SDL_KeyboardEvent {
    Uint32 type;
    Uint8 state;
    Uint8 repeat;
    SDL_Keysym keysym;
} SDL_KeyboardEvent;

typedef struct SDL_MouseButtonEvent {
    Uint32 type;
    Uint32 which;
    Uint8 button;
    Uint8 state;
    Sint32 x, y;
} SDL_MouseButtonEvent;

typedef struct SDL_ControllerButtonEvent {
    Uint32 type;
    Uint8 button;
    Uint8 state;
} SDL_ControllerButtonEvent;

typedef struct SDL_TouchFingerEvent {
    Uint32 type;
    Sint64 touchId;
    Sint64 fingerId;
    float x, y;
} SDL_TouchFingerEvent;

typedef union SDL_Event {
    Uint32 type;
    SDL_KeyboardEvent key;
    SDL_MouseButtonEvent button;
    SDL_ControllerButtonEvent cbutton;
    SDL_TouchFingerEvent tfinger;
} SDL_Event;

#define SDL_free(p) free(p)

int      SDL_Init(Uint32 flags);
void     SDL_Quit(void);
void     SDL_QuitSubSystem(Uint32 flags);
int      SDL_SetHint(const char *name, const char *value);
Uint32   SDL_GetTicks(void);
void     SDL_Delay(Uint32 ms);
int      SDL_ShowSimpleMessageBox(Uint32 flags, const char *title, const char *msg, void *win);
void     SDL_StartTextInput(void);
void     SDL_StopTextInput(void);
int      SDL_GetNumTouchFingers(Sint64 touchId);

SDL_AudioDeviceID SDL_OpenAudioDevice(const char *dev, int iscapture, const SDL_AudioSpec *desired, SDL_AudioSpec *obtained, int allowed);
void     SDL_CloseAudio(void);
void     SDL_PauseAudioDevice(SDL_AudioDeviceID dev, int pause_on);
void     SDL_LockAudioDevice(SDL_AudioDeviceID dev);
void     SDL_UnlockAudioDevice(SDL_AudioDeviceID dev);
void     SDL_MixAudioFormat(Uint8 *dst, const Uint8 *src, SDL_AudioFormat format, Uint32 len, int volume);

int      SDL_NumJoysticks(void);
int      SDL_IsGameController(int idx);
SDL_GameController *SDL_GameControllerOpen(int idx);
void     SDL_GameControllerClose(SDL_GameController *gc);
int      SDL_GameControllerGetAttached(SDL_GameController *gc);
Sint16   SDL_GameControllerGetAxis(SDL_GameController *gc, SDL_GameControllerAxis axis);
Uint8    SDL_GameControllerGetButton(SDL_GameController *gc, SDL_GameControllerButton button);
int      SDL_GameControllerRumble(SDL_GameController *gc, Uint16 lo, Uint16 hi, Uint32 duration_ms);

SDL_RWops *SDL_RWFromFile(const char *file, const char *mode);
Sint64   SDL_RWsize(SDL_RWops *ctx);
size_t   SDL_RWread(SDL_RWops *ctx, void *ptr, size_t size, size_t maxnum);
size_t   SDL_RWwrite(SDL_RWops *ctx, const void *ptr, size_t size, size_t num);
int      SDL_RWclose(SDL_RWops *ctx);
char    *SDL_GetPrefPath(const char *org, const char *app);

#ifdef __cplusplus
}
#endif

#endif
