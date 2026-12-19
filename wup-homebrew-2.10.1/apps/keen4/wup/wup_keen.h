/* wup_keen.h: Native libwup platform layer for Commander Keen 4 (Omnispeak) on Wii U GamePad. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int         wup_keen_ensure_data(void);
const char *wup_keen_datadir(void);
const char *wup_keen_savedir(void);
void        wup_keen_show_error(const char *msg);
void        wup_keen_quit(const char *msg) __attribute__((noreturn));
void        wup_keen_rumble(int ms);
void        wup_keen_update_rumble(void);
void        wup_keen_cycle_aspect(void);
int         wup_keen_is_large_rest_taken(void);
void        wup_keen_mark_large_rest_taken(void);
int         wup_keen_audio_muted(void);

int         omnispeak_main(int argc, char *argv[]);

#ifdef __cplusplus
}
#endif
