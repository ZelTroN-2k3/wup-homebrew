/* Moonlight's sounds, the Homebrew Menu's own (wup_tone.h: made with integer maths, nothing stored): the click when the
 * selection moves, something is pressed or a game starts. Silent when the menu's sound is off (the hand-off block's
 * WUP_UI_QUIET). */
#include "wup.h"
#include "handoff.h"
#include "wup_tone.h"
#include "sound.h"

static int16_t click[2 * CLICK];
static int made, open_, quiet = -1;
static int on(void) {
    if (quiet < 0) quiet = (wup_handoff()->ui & WUP_UI_SET) && (wup_handoff()->ui & WUP_UI_QUIET);
    if (quiet) return 0;
    if (!open_) open_ = wup_audio_open() == 0;
    return open_;
}
void sound_click(void) {
    static uint32_t last;
    uint32_t now = wup_us();
    if (now - last < 40000 || !on()) return;          /* (one click for one action) */
    last = now;
    if (!made) { make_click(click); made = 1; }
    wup_audio_queue(click, CLICK);
}
