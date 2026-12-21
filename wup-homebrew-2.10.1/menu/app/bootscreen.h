#pragma once

#define BOOTSCREEN_PATH       "/config/boot.bmp"
#define BOOTSCREEN_TMP        "/config/.boot_tmp.bmp"
#define BOOTSCREEN_DUR_PATH   "/config/boot_dur"
#define BOOTSCREEN_STYLE_PATH "/config/boot_style"
#define BOOTSCREEN_MAX_BYTES  (1300u * 1024u)   /* 854x480x3 + header ~= 1.23 MB */

/* Duration modes persisted in /config/boot_dur:
 * 0 = 1 s, 1 = 2 s (default), 2 = 4 s, 3 = 6 s, 4 = Wait for press / touch */
#define BOOTSCREEN_DUR_COUNT 5
#define BOOTSCREEN_DUR_HOLD  4

/* Built-in animated styles persisted in /config/boot_style:
 * 0 = Moderne Wii U, 1 = BIOS / Terminal, 2 = Retro Pixel, 3 = Neon Cyberwave */
#define BOOTSCREEN_STYLE_COUNT 4

int bootscreen_dur_get(void);
void bootscreen_dur_set(int mode);
const char *bootscreen_dur_label(int mode);

int bootscreen_style_get(void);
void bootscreen_style_set(int style);
const char *bootscreen_style_label(int style);

/* Validate an uncompressed 24-bit BMP on littlefs (1..854 x 1..480). Returns 1 if valid. */
int bootscreen_validate_bmp(const char *path, int *out_w, int *out_h);

/* Returns 1 if a valid custom /config/boot.bmp is installed. */
int bootscreen_has_custom(void);

/* Run the Boot-Screen (custom BMP if present, otherwise selected built-in animated style).
 * preview == 0: cold boot (before LVGL is active; libwup fades in on frame 0, exits faded to black).
 * preview == 1: invoked from Settings > Appearance (fades out Settings, runs splash, exits faded to black). */
void bootscreen_run(int preview);
