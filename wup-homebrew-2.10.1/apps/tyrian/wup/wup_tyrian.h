/* wup_tyrian.h: Native libwup platform layer for Tyrian 2000 (OpenTyrian) on Wii U GamePad. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

const char *wup_tyrian_pak_path(void);
const char *wup_tyrian_savedir(void);
void        wup_tyrian_show_error(const char *title, const char *line1, const char *line2);
void        wup_tyrian_quit(int code) __attribute__((noreturn));
void        wup_tyrian_rumble(int ms);
void        wup_tyrian_init_screen8(void);
void        wup_tyrian_set_palette(int index, uint8_t r, uint8_t g, uint8_t b);
void        wup_tyrian_blit8(const uint8_t *pixels, int pitch, int w, int h);
void        wup_tyrian_cycle_aspect(void);
void        wup_tyrian_get_dst_rect(int *x, int *y, int *w, int *h);

int         opentyrian_main(int argc, char *argv[]);

#ifdef __cplusplus
}
#endif
