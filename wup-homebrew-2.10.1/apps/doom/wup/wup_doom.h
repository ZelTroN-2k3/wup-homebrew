/* wup_doom.h: Native libwup platform hooks for DOOM (Shareware Episode 1) on Wii U GamePad. */
#pragma once
#include <stdint.h>

const char *wup_doom_pak_path(void);
const char *wup_doom_savedir(void);
void        wup_doom_show_error(const char *title, const char *line1, const char *line2);
void        wup_doom_quit(int code) __attribute__((noreturn));
void        wup_doom_rumble(int ms);
void        wup_doom_cycle_aspect(void);
int         wup_doom_is_muted(void);
void        wup_doom_poll_analog(void);
void        wup_doom_audio_shutdown(void);
