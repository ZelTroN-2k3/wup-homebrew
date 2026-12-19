/* wup_jazz.h: Native libwup platform hooks for Jazz Jackrabbit (OpenJazz) on Wii U GamePad. */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

const char *wup_jazz_pak_path(void);
const char *wup_jazz_savedir(void);
void        wup_jazz_show_error(const char *title, const char *line1, const char *line2);
void        wup_jazz_quit(int code) __attribute__((noreturn));
void        wup_jazz_rumble(int ms);
void        wup_jazz_cycle_aspect(void);
const char *wup_jazz_last_error(void);

int         openjazz_main(int argc, char *argv[]);

#ifdef __cplusplus
}
#endif
