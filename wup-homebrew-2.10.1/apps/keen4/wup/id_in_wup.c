/* id_in_wup.c: Native Wii U GamePad input backend for Commander Keen 4 (Omnispeak).
 *  Controls:
 *    D-Pad / Left Stick : Move / Aim / Menu navigation
 *    B                  : Jump (and Menu confirm / Yes)
 *    Y or R             : Fire Neural Stunner
 *    X or ZR            : Pogo Stick
 *    A                  : Status screen / Menu confirm / Yes
 *    L                  : QuickSave (F5)
 *    ZL                 : QuickLoad (F9)
 *    PLUS (+)           : Menu / Pause / Back (Escape)
 *    MINUS (-)          : Cycle screen format (4:3 / Full / 2x+Border)
 *    Touchscreen        : Top half = Status/Enter, Bottom half = Menu/Escape
 *    HOME               : Clean exit back to Homebrew Menu */
#include <string.h>

#include "wup.h"
#include "wup_keen.h"
#include "id_in.h"
#include "id_us.h"

#define STICK_DZ 320

enum {
    VBTN_UP = 0, VBTN_DOWN, VBTN_LEFT, VBTN_RIGHT,
    VBTN_JUMP, VBTN_POGO, VBTN_FIRE, VBTN_ENTER,
    VBTN_ESC, VBTN_QSAVE, VBTN_QLOAD,
    VBTN_COUNT
};

static const IN_ScanCode vbtn_sc[VBTN_COUNT] = {
    IN_SC_UpArrow,
    IN_SC_DownArrow,
    IN_SC_LeftArrow,
    IN_SC_RightArrow,
    IN_SC_Control,   /* Jump */
    IN_SC_Alt,       /* Pogo */
    IN_SC_Space,     /* Fire */
    IN_SC_Enter,     /* Status / Confirm */
    IN_SC_Escape,    /* Menu / Back */
    IN_SC_F5,        /* QuickSave */
    IN_SC_F9         /* QuickLoad */
};

static uint8_t vbtn_prev[VBTN_COUNT];
static unsigned raw_prev = 0;

static void IN_WUP_Startup(bool disableJoysticks) {
    (void)disableJoysticks;
    memset(vbtn_prev, 0, sizeof vbtn_prev);
    raw_prev = wup_buttons();
}

static void IN_WUP_PumpEvents(void) {
    wup_keen_update_rumble();

    unsigned b = wup_buttons();
    unsigned pressed = b & ~raw_prev;
    raw_prev = b;

    if (pressed & WUP_HOME) {
        Quit(NULL);
        return;
    }
    if (pressed & WUP_MINUS) {
        wup_keen_cycle_aspect();
    }

    int sx = wup_stick(0, 0);
    int sy = wup_stick(0, 1); /* wup_stick: +Y is UP, -Y is DOWN */

    int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
    int touch_enter = (td && ty < GFX_H / 2) ? 1 : 0;
    int touch_esc   = (td && ty >= GFX_H / 2) ? 1 : 0;

    uint8_t cur[VBTN_COUNT];
    cur[VBTN_UP]    = ((b & WUP_UP)    || sy >  STICK_DZ) ? 1 : 0;
    cur[VBTN_DOWN]  = ((b & WUP_DOWN)  || sy < -STICK_DZ) ? 1 : 0;
    cur[VBTN_LEFT]  = ((b & WUP_LEFT)  || sx < -STICK_DZ) ? 1 : 0;
    cur[VBTN_RIGHT] = ((b & WUP_RIGHT) || sx >  STICK_DZ) ? 1 : 0;
    cur[VBTN_JUMP]  = (b & WUP_B) ? 1 : 0;
    cur[VBTN_POGO]  = (b & (WUP_X | WUP_ZR)) ? 1 : 0;
    cur[VBTN_FIRE]  = (b & (WUP_Y | WUP_R)) ? 1 : 0;
    cur[VBTN_ENTER] = ((b & WUP_A) || touch_enter) ? 1 : 0;
    cur[VBTN_ESC]   = ((b & WUP_PLUS) || touch_esc) ? 1 : 0;
    cur[VBTN_QSAVE] = (b & WUP_L) ? 1 : 0;
    cur[VBTN_QLOAD] = (b & WUP_ZL) ? 1 : 0;

    for (int i = 0; i < VBTN_COUNT; i++) {
        if (cur[i] != vbtn_prev[i]) {
            if (cur[i]) {
                IN_HandleKeyDown(vbtn_sc[i], false);
            } else {
                IN_HandleKeyUp(vbtn_sc[i], false);
            }
            vbtn_prev[i] = cur[i];
        }
    }
}

static void IN_WUP_WaitKey(void) {
    while (IN_GetLastScan() == IN_SC_None) {
        IN_WUP_PumpEvents();
        wup_sleep(8);
    }
}

static bool IN_WUP_StartJoy(int joystick) { (void)joystick; return false; }
static void IN_WUP_StopJoy(int joystick) { (void)joystick; }
static bool IN_WUP_JoyPresent(int joystick) { (void)joystick; return false; }
static void IN_WUP_JoyGetAbs(int joystick, int *x, int *y) {
    (void)joystick;
    if (x) *x = 0;
    if (y) *y = 0;
}
static uint16_t IN_WUP_JoyGetButtons(int joystick) { (void)joystick; return 0; }
static const char *IN_WUP_JoyGetName(int joystick) { (void)joystick; return NULL; }

IN_Backend in_wup_backend = {
    .startup = IN_WUP_Startup,
    .shutdown = NULL,
    .pumpEvents = IN_WUP_PumpEvents,
    .waitKey = IN_WUP_WaitKey,
    .joyStart = IN_WUP_StartJoy,
    .joyStop = IN_WUP_StopJoy,
    .joyPresent = IN_WUP_JoyPresent,
    .joyGetAbs = IN_WUP_JoyGetAbs,
    .joyGetButtons = IN_WUP_JoyGetButtons,
    .joyGetName = IN_WUP_JoyGetName,
    .joyGetButtonName = NULL,
    .startTextInput = NULL,
    .stopTextInput = NULL,
    .joyAxisMin = -1000,
    .joyAxisMax =  1000,
    .supportsTextEvents = false,
};

IN_Backend *IN_Impl_GetBackend(void) {
    return &in_wup_backend;
}
