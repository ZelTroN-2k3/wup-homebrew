#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef enum {
    SYS_NONE = 0,
    SYS_GB,
    SYS_GBC,
    SYS_NES,
    SYS_SMS,
    SYS_GG,
    SYS_PCE,
    SYS_COUNT
} console_id_t;

typedef enum {
    CORE_GAMBATTE = 0,
    CORE_QUICKNES = 1,
    CORE_SMSPLUS  = 2,
    CORE_PCEFAST  = 3,
    CORE_COUNT    = 4
} core_id_t;

typedef enum {
    ASPECT_PIXEL = 0,
    ASPECT_43    = 1,
    ASPECT_FULL  = 2,
    ASPECT_COUNT = 3
} aspect_mode_t;

typedef struct {
    char path[192];
    char title[80];
    char ext[8];
    console_id_t sys;
    core_id_t core;
    uint32_t size;
    uint8_t is_zip;
} rom_entry_t;

typedef void (*core_progress_cb)(int idx, int total, const char *name);

/* Ensure all 4 bundled .so cores exist in /apps/multiemu/cores/ (extracts on 1st boot) */
int host_ensure_cores(core_progress_cb cb);

/* Detect console from extension or inside a .zip file */
console_id_t host_detect_rom(const char *path, char *out_ext, size_t ext_cap, uint8_t *out_is_zip);
core_id_t host_core_for_sys(console_id_t sys);

/* Load & run a ROM */
int  host_load_game(const rom_entry_t *rom, int audio_muted, char *err_buf, size_t err_cap);
void host_unload_game(void);
void host_reset_game(void);
void host_run_frame(void);

/* Display & OSD settings */
void host_set_aspect(int mode);
int  host_get_aspect(void);
void host_set_show_fps(int on);
int  host_get_show_fps(void);
int  host_get_current_fps(void);
void host_enter_video_ui(void);
void host_enter_video_game(void);

/* Save states (slots 0..2) & SRAM */
bool host_state_exists(int slot);
bool host_save_state(int slot);
bool host_load_state(int slot);
void host_save_sram(void);
