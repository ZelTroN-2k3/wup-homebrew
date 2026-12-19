/* wup_pop.h: Native libwup platform hooks for Prince of Persia (SDLPoP) on Wii U GamePad. */
#pragma once
#include <stdint.h>

const char *wup_pop_savedir(void);
void        wup_pop_show_error(const char *title, const char *line1, const char *line2);
void        wup_pop_quit(int code) __attribute__((noreturn));
void        wup_pop_rumble(int ms);
void        wup_pop_cycle_aspect(void);
void        wup_pop_set_overlay(void *surf, const void *rect);
int         wup_pop_main(int argc, char *argv[]);
