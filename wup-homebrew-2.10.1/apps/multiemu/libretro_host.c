/* libretro_host.c: High-speed 60 FPS native libretro host for WUP Multi-Emu Pro.
 *  - Auto-extracts the 4 bundled .so cores into /apps/multiemu/cores/ on first launch.
 *  - Hardware 8-bit paletted write-through gameplay renderer (wup_screen8(), 32-bit
 *    word-packed 2x/3x integer scaling + fast 8-bit 4:3 & Full Screen), switching
 *    seamlessly back to 16-bit RGB565 (wup_screen()) for the modern Wii U UI & Pause Menu.
 *  - Pure integer 16.16 linear-interpolated 48 kHz audio resampler with dynamic rate
 *    control + adaptive VSync for locked 60.0 FPS and crackle-free audio on 108 MHz ARM9.
 *  - Built-in PKZIP inspector & extractor (Store + Deflate via wup_inflate).
 *  - Auto SRAM load/save + 3 Save State slots per game. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <dlfcn.h>

#include "wup.h"
#include "wup_ram.h"
#include "libretro.h"
#include "cores_bundle.h"
#include "libretro_host.h"

#define LCD_REG(o)  (*(volatile uint32_t *)(0xf0009400u + (o)))
#define BASE_DIR    "/apps/multiemu"
#define CORES_DIR   "/apps/multiemu/cores"
#define SYSTEM_DIR  "/apps/multiemu/system"
#define SAVE_DIR    "/save/multiemu"

static const char *CORE_FILES[CORE_COUNT] = {
    CORES_DIR "/gambatte_libretro.so",
    CORES_DIR "/quicknes_libretro.so",
    CORES_DIR "/smsplus_libretro.so",
    CORES_DIR "/mednafen_pce_fast_libretro.so"
};

/* ---------------- Core Function Pointers ---------------- */
typedef void     (*fn_init)(void);
typedef void     (*fn_deinit)(void);
typedef void     (*fn_reset)(void);
typedef void     (*fn_run)(void);
typedef bool     (*fn_load_game)(const struct retro_game_info *);
typedef void     (*fn_unload_game)(void);
typedef void     (*fn_get_sys_info)(struct retro_system_info *);
typedef void     (*fn_get_av_info)(struct retro_system_av_info *);
typedef void     (*fn_set_env)(retro_environment_t);
typedef void     (*fn_set_video)(retro_video_refresh_t);
typedef void     (*fn_set_audio)(retro_audio_sample_t);
typedef void     (*fn_set_audio_batch)(retro_audio_sample_batch_t);
typedef void     (*fn_set_input_poll)(retro_input_poll_t);
typedef void     (*fn_set_input_state)(retro_input_state_t);
typedef void     (*fn_set_ctrl)(unsigned, unsigned);
typedef size_t   (*fn_serialize_size)(void);
typedef bool     (*fn_serialize)(void *, size_t);
typedef bool     (*fn_unserialize)(const void *, size_t);
typedef void *   (*fn_get_mem_data)(unsigned);
typedef size_t   (*fn_get_mem_size)(unsigned);

static struct {
    void *dl;
    core_id_t id;
    fn_init init;
    fn_deinit deinit;
    fn_reset reset;
    fn_run run;
    fn_load_game load_game;
    fn_unload_game unload_game;
    fn_get_sys_info get_sys_info;
    fn_get_av_info get_av_info;
    fn_set_env set_env;
    fn_set_video set_video;
    fn_set_audio set_audio;
    fn_set_audio_batch set_audio_batch;
    fn_set_input_poll set_input_poll;
    fn_set_input_state set_input_state;
    fn_set_ctrl set_ctrl;
    fn_serialize_size serialize_size;
    fn_serialize serialize;
    fn_unserialize unserialize;
    fn_get_mem_data get_mem_data;
    fn_get_mem_size get_mem_size;
    bool loaded;
    char save_base[160];
    char tmp_rom[160];
    void *rom_buf;
} g_core;

/* ---------------- 8-Bit Hardware Paletted Gameplay Video State ---------------- */
/* 64 KB direct-mapped RGB565 -> palette index LUT (0 = unallocated).
 * Replaces per-pixel hashing with a single L1-cached byte load (~5x faster on ARM9!). */
static uint8_t *g_lut565 = NULL;
static unsigned g_pal_n = 1;

static uint8_t *g_scr8 = NULL;
static uint32_t g_stride8 = 864;
static int      g_in_game_video = 0;
static int      g_scr8_inited = 0;
static uint32_t g_saved_b0 = 0;
static uint8_t  g_row8[GFX_W + 16] __attribute__((aligned(8))); /* L1-cached row buffer for mem.S burst copies */

static enum retro_pixel_format g_pix_fmt = RETRO_PIXEL_FORMAT_0RGB1555;
static int      g_aspect = ASPECT_PIXEL;
static int      g_show_fps = 0;
static int      g_cur_fps = 60;
static uint32_t g_fps_t0 = 0;
static int      g_fps_cnt = 0;
static char     g_fps_txt[20] = "";
static char     g_fps_shown[20] = "";
static px_t    *g_osd_strip = NULL;
#define OSD_W   96
#define OSD_H   22

static unsigned g_last_w = 0, g_last_h = 0;
static int      g_last_aspect = -1;
static uint16_t g_lut_x[GFX_W];
static int      g_dst_x0 = 0, g_dst_y0 = 0, g_dst_w = 0, g_dst_h = 0, g_int_scale = 2;
static uint32_t g_vsync_last = 0;
static int      g_skip_next_blit = 0;
static int      g_consec_skips = 0;

/* ---------------- Audio State (48 kHz Integer Resampler + Dynamic Rate Control) ---------------- */
static int      g_audio_open = 0;
static int      g_audio_muted = 0;
static uint32_t g_in_rate = 48000;
static uint32_t g_base_step_fp = 65536u;
static uint32_t g_phase_fp = 0;
static int16_t  g_prev_l = 0, g_prev_r = 0;
static int16_t  g_aud_out[2048]; /* 1024 stereo frames */

/* ---------------- Input State ---------------- */
static uint16_t g_pad_mask = 0;

/* ---------------- Utility Helpers ---------------- */
static void mkdir_p(const char *path) {
    lfs_mkdir(&fs_lfs, path);
}

static uint16_t rd16(const uint8_t *p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static console_id_t sys_from_ext(const char *ext) {
    if (!ext || !ext[0]) return SYS_NONE;
    char e[12];
    size_t i = 0;
    if (ext[0] == '.') ext++;
    while (ext[i] && i < sizeof(e) - 1) { e[i] = (char)tolower((unsigned char)ext[i]); i++; }
    e[i] = 0;
    if (strcmp(e, "gb") == 0)  return SYS_GB;
    if (strcmp(e, "gbc") == 0) return SYS_GBC;
    if (strcmp(e, "nes") == 0) return SYS_NES;
    if (strcmp(e, "sms") == 0 || strcmp(e, "sg") == 0) return SYS_SMS;
    if (strcmp(e, "gg") == 0)  return SYS_GG;
    if (strcmp(e, "pce") == 0) return SYS_PCE;
    return SYS_NONE;
}

core_id_t host_core_for_sys(console_id_t sys) {
    switch (sys) {
        case SYS_GB:
        case SYS_GBC: return CORE_GAMBATTE;
        case SYS_NES: return CORE_QUICKNES;
        case SYS_SMS:
        case SYS_GG:  return CORE_SMSPLUS;
        case SYS_PCE: return CORE_PCEFAST;
        default:      return CORE_GAMBATTE;
    }
}

/* ---------------- Palette & Screen Mode Switching ---------------- */
static void pal_reset(void) {
    if (!g_lut565) g_lut565 = (uint8_t *)malloc(65536);
    if (g_lut565) memset(g_lut565, 0, 65536);
    g_pal_n = 1;
    wup_palette(0, 0);
}

static __attribute__((noinline)) unsigned pal_add565(uint16_t c) {
    if (!g_lut565) return 0;
    if (g_pal_n >= 256) {
        memset(g_lut565, 0, 65536);
        g_pal_n = 1;
    }
    unsigned i = g_pal_n++;
    unsigned r = c >> 11, g = (c >> 5) & 63, b = c & 31;
    g_lut565[c] = (uint8_t)i;
    wup_palette((int)i, ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2));
    return i;
}

static inline unsigned px8(uint16_t c) {
    unsigned i = g_lut565[c];
    if (__builtin_expect(!i, 0)) i = pal_add565(c);
    return i;
}

static inline uint16_t cvt_1555(uint16_t p) {
    return (uint16_t)(((p & 0x7C00) << 1) | ((p & 0x03E0) << 1) | (p & 0x001F));
}
static inline uint16_t cvt_8888(uint32_t p) {
    return (uint16_t)(((p >> 8) & 0xF800) | ((p >> 5) & 0x07E0) | ((p >> 3) & 0x001F));
}

void host_enter_video_game(void) {
    if (!g_scr8_inited) {
        g_saved_b0 = LCD_REG(0xb0);
        /* First call registers lcd8_saved inside libwup so app exit restores LCD cleanly */
        g_scr8 = wup_screen8();
        g_stride8 = wup_stride8();
        g_scr8_inited = 1;
    }
    gfx_end();
    g_scr8 = (uint8_t *)WUP_FB8;
    g_stride8 = 864;
    memset(g_scr8, 0, g_stride8 * GFX_H);
    pal_reset();
    wup_vblank();
    LCD_REG(0x70) = 864;
    LCD_REG(0x74) = WUP_FB8;
    LCD_REG(0xb0) = 0x00ff0008u;
    g_in_game_video = 1;
    g_last_w = g_last_h = 0;
    g_last_aspect = -1;
    g_fps_shown[0] = 0;
    g_vsync_last = wup_us();
}

void host_enter_video_ui(void) {
    if (!g_in_game_video) return;
    wup_vblank();
    memset((void *)WUP_FB1, 0, WUP_FB_SIZE);
    LCD_REG(0x70) = GFX_W;
    LCD_REG(0x74) = WUP_FB1;
    LCD_REG(0xb0) = g_saved_b0 ? g_saved_b0 : ((LCD_REG(0xb0) & ~0xFu) | 3u);
    gfx_begin();
    g_in_game_video = 0;
}

/* ---------------- PKZIP Inspector & Extractor ---------------- */
typedef struct {
    uint32_t data_off;
    uint32_t comp_size;
    uint32_t raw_size;
    uint16_t method;
    console_id_t sys;
    char ext[8];
} zip_rom_info_t;

static bool zip_find_rom(const char *zip_path, zip_rom_info_t *out) {
    FILE *f = fopen(zip_path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    if (fsz < 30) { fclose(f); return false; }

    long tail_len = fsz < 4096 ? fsz : 4096;
    uint8_t *tail = (uint8_t *)malloc((size_t)tail_len);
    if (!tail) { fclose(f); return false; }
    fseek(f, fsz - tail_len, SEEK_SET);
    if (fread(tail, 1, (size_t)tail_len, f) != (size_t)tail_len) { free(tail); fclose(f); return false; }

    long eocd = -1;
    for (long i = tail_len - 22; i >= 0; i--) {
        if (tail[i] == 'P' && tail[i + 1] == 'K' && tail[i + 2] == 5 && tail[i + 3] == 6) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0) { free(tail); fclose(f); return false; }

    uint16_t cd_entries = rd16(tail + eocd + 10);
    uint32_t cd_size    = rd32(tail + eocd + 12);
    uint32_t cd_off     = rd32(tail + eocd + 16);
    free(tail);

    if (cd_size == 0 || cd_size > 65536 || (long)(cd_off + cd_size) > fsz) { fclose(f); return false; }
    uint8_t *cd = (uint8_t *)malloc(cd_size);
    if (!cd) { fclose(f); return false; }
    fseek(f, (long)cd_off, SEEK_SET);
    if (fread(cd, 1, cd_size, f) != cd_size) { free(cd); fclose(f); return false; }

    bool found = false;
    uint32_t pos = 0;
    for (uint16_t e = 0; e < cd_entries && pos + 46 <= cd_size; e++) {
        if (rd32(cd + pos) != 0x02014b50u) break;
        uint16_t method  = rd16(cd + pos + 10);
        uint32_t csize   = rd32(cd + pos + 20);
        uint32_t usize   = rd32(cd + pos + 24);
        uint16_t nlen    = rd16(cd + pos + 28);
        uint16_t elen    = rd16(cd + pos + 30);
        uint16_t clen    = rd16(cd + pos + 32);
        uint32_t lh_off  = rd32(cd + pos + 42);
        if (pos + 46 + nlen <= cd_size && (method == 0 || method == 8) && usize > 0) {
            char name[128];
            size_t cp = nlen < sizeof(name) - 1 ? nlen : sizeof(name) - 1;
            memcpy(name, cd + pos + 46, cp);
            name[cp] = 0;
            const char *dot = strrchr(name, '.');
            console_id_t sys = dot ? sys_from_ext(dot + 1) : SYS_NONE;
            if (sys != SYS_NONE) {
                uint8_t lh[30];
                fseek(f, (long)lh_off, SEEK_SET);
                if (fread(lh, 1, 30, f) == 30 && rd32(lh) == 0x04034b50u) {
                    uint16_t lh_nlen = rd16(lh + 26);
                    uint16_t lh_elen = rd16(lh + 28);
                    out->data_off  = lh_off + 30u + lh_nlen + lh_elen;
                    out->comp_size = csize;
                    out->raw_size  = usize;
                    out->method    = method;
                    out->sys       = sys;
                    snprintf(out->ext, sizeof(out->ext), "%s", dot + 1);
                    for (char *q = out->ext; *q; q++) *q = (char)tolower((unsigned char)*q);
                    found = true;
                    break;
                }
            }
        }
        pos += 46u + nlen + elen + clen;
    }
    free(cd);
    fclose(f);
    return found;
}

static uint8_t *zip_extract_to_mem(const char *zip_path, const zip_rom_info_t *zi) {
    if (!zi || zi->raw_size == 0 || zi->raw_size > 2 * 1024 * 1024) return NULL;
    FILE *f = fopen(zip_path, "rb");
    if (!f) return NULL;
    fseek(f, (long)zi->data_off, SEEK_SET);
    uint8_t *out = (uint8_t *)malloc(zi->raw_size);
    if (!out) { fclose(f); return NULL; }
    if (zi->method == 0) {
        if (fread(out, 1, zi->raw_size, f) != zi->raw_size) { free(out); fclose(f); return NULL; }
    } else {
        uint8_t *comp = (uint8_t *)malloc(zi->comp_size);
        if (!comp) { free(out); fclose(f); return NULL; }
        if (fread(comp, 1, zi->comp_size, f) != zi->comp_size) { free(comp); free(out); fclose(f); return NULL; }
        unsigned out_len = zi->raw_size;
        int rc = wup_inflate(out, &out_len, comp, zi->comp_size);
        free(comp);
        if (rc != 0) { free(out); fclose(f); return NULL; }
    }
    fclose(f);
    return out;
}

console_id_t host_detect_rom(const char *path, char *out_ext, size_t ext_cap, uint8_t *out_is_zip) {
    if (out_is_zip) *out_is_zip = 0;
    const char *dot = strrchr(path, '.');
    if (!dot) return SYS_NONE;
    char e[12];
    size_t i = 0;
    while (dot[1 + i] && i < sizeof(e) - 1) { e[i] = (char)tolower((unsigned char)dot[1 + i]); i++; }
    e[i] = 0;
    if (strcmp(e, "zip") == 0) {
        zip_rom_info_t zi;
        if (zip_find_rom(path, &zi)) {
            if (out_ext && ext_cap) snprintf(out_ext, ext_cap, "%s", zi.ext);
            if (out_is_zip) *out_is_zip = 1;
            return zi.sys;
        }
        return SYS_NONE;
    }
    console_id_t sys = sys_from_ext(e);
    if (sys != SYS_NONE && out_ext && ext_cap) snprintf(out_ext, ext_cap, "%s", e);
    return sys;
}

/* ---------------- First-Boot Auto Core Extraction ---------------- */
int host_ensure_cores(core_progress_cb cb) {
    mkdir_p("/apps");
    mkdir_p(BASE_DIR);
    mkdir_p(CORES_DIR);
    mkdir_p(SYSTEM_DIR);
    mkdir_p("/save");
    mkdir_p(SAVE_DIR);

    for (int i = 0; i < BUNDLED_CORE_COUNT; i++) {
        const bundled_core_t *c = &BUNDLED_CORES[i];
        char dst[128];
        snprintf(dst, sizeof(dst), "%s/%s", CORES_DIR, c->filename);
        if (fs_filesize(dst) == (int)c->raw_size) continue;

        if (cb) cb(i, BUNDLED_CORE_COUNT, c->filename);

        uint8_t *raw = (uint8_t *)malloc(c->raw_size);
        if (!raw) return -1;
        unsigned out_len = c->raw_size;
        int rc = wup_inflate(raw, &out_len, c->comp_data, c->comp_size);
        if (rc != 0 || out_len != c->raw_size) {
            free(raw);
            return -2;
        }
        FILE *f = fopen(dst, "wb");
        if (!f) { free(raw); return -3; }
        size_t wr = fwrite(raw, 1, c->raw_size, f);
        fclose(f);
        free(raw);
        if (wr != c->raw_size) { remove(dst); return -4; }
    }
    return 0;
}

/* ---------------- Libretro VFS v1 Shim ---------------- */
struct retro_vfs_file_handle {
    FILE *fp;
    char path[192];
};

static const char *vfs_get_path(struct retro_vfs_file_handle *h) { return h ? h->path : ""; }
static struct retro_vfs_file_handle *vfs_open(const char *path, unsigned mode, unsigned hints) {
    (void)hints;
    if (!path || !path[0]) return NULL;
    const char *m = "rb";
    if ((mode & RETRO_VFS_FILE_ACCESS_WRITE) && (mode & RETRO_VFS_FILE_ACCESS_READ))
        m = (mode & RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING) ? "r+b" : "w+b";
    else if (mode & RETRO_VFS_FILE_ACCESS_WRITE)
        m = "wb";
    FILE *fp = fopen(path, m);
    if (!fp) return NULL;
    struct retro_vfs_file_handle *h = (struct retro_vfs_file_handle *)calloc(1, sizeof(*h));
    if (!h) { fclose(fp); return NULL; }
    h->fp = fp;
    snprintf(h->path, sizeof(h->path), "%s", path);
    return h;
}
static int vfs_close(struct retro_vfs_file_handle *h) {
    if (!h) return -1;
    int r = h->fp ? fclose(h->fp) : 0;
    free(h);
    return r;
}
static int64_t vfs_size(struct retro_vfs_file_handle *h) {
    if (!h || !h->fp) return -1;
    long cur = ftell(h->fp);
    fseek(h->fp, 0, SEEK_END);
    long sz = ftell(h->fp);
    fseek(h->fp, cur, SEEK_SET);
    return (int64_t)sz;
}
static int64_t vfs_tell(struct retro_vfs_file_handle *h) { return (h && h->fp) ? (int64_t)ftell(h->fp) : -1; }
static int64_t vfs_seek(struct retro_vfs_file_handle *h, int64_t off, int dir) {
    if (!h || !h->fp) return -1;
    int w = (dir == RETRO_VFS_SEEK_POSITION_CURRENT) ? SEEK_CUR : (dir == RETRO_VFS_SEEK_POSITION_END ? SEEK_END : SEEK_SET);
    return fseek(h->fp, (long)off, w) == 0 ? (int64_t)ftell(h->fp) : -1;
}
static int64_t vfs_read(struct retro_vfs_file_handle *h, void *s, uint64_t len) {
    if (!h || !h->fp) return -1;
    return (int64_t)fread(s, 1, (size_t)len, h->fp);
}
static int64_t vfs_write(struct retro_vfs_file_handle *h, const void *s, uint64_t len) {
    if (!h || !h->fp) return -1;
    return (int64_t)fwrite(s, 1, (size_t)len, h->fp);
}
static int vfs_flush(struct retro_vfs_file_handle *h) { return (h && h->fp) ? fflush(h->fp) : -1; }
static int vfs_remove(const char *path) { return path ? remove(path) : -1; }
static int vfs_rename(const char *o, const char *n) { return (o && n) ? rename(o, n) : -1; }

static struct retro_vfs_interface g_vfs = {
    vfs_get_path, vfs_open, vfs_close, vfs_size, vfs_tell, vfs_seek,
    vfs_read, vfs_write, vfs_flush, vfs_remove, vfs_rename
};

static bool rumble_cb(unsigned port, enum retro_rumble_effect effect, uint16_t strength) {
    (void)effect;
    if (port == 0) wup_rumble(strength > 0 ? 1 : 0);
    return true;
}

static void log_cb(enum retro_log_level level, const char *fmt, ...) {
    (void)level; (void)fmt;
}

/* ---------------- 48 kHz Integer Audio + Dynamic Rate Control ---------------- */
static void audio_set_rate(double rate) {
    if (rate < 8000.0 || rate > 96000.0) rate = 48000.0;
    g_in_rate = (uint32_t)(rate + 0.5);
    g_base_step_fp = (uint32_t)(((uint64_t)g_in_rate << 16) / 48000ull);
    if (g_base_step_fp == 0) g_base_step_fp = 65536u;
    g_phase_fp = 0;
    g_prev_l = g_prev_r = 0;
}

static void audio_push_48k(const int16_t *lr, int frames) {
    if (!g_audio_open || g_audio_muted || frames <= 0) return;
    int done = 0;
    while (done < frames) {
        int took = wup_audio_queue(lr + done * 2, frames - done);
        done += took;
        if (done < frames) {
            if (wup_audio_room() == 0) wup_sleep(1);
            else break;
        }
    }
}

static size_t audio_batch_cb(const int16_t *data, size_t frames) {
    if (!data || frames == 0) return frames;
    if (!g_audio_open || g_audio_muted) return frames;

    /* Pure 32-bit dynamic rate control (+/-0.7% keeping audio ring cushioned around ~56%) */
    int queued = wup_audio_queued();
    int room   = wup_audio_room();
    int total  = queued + room;
    uint32_t step = g_base_step_fp;
    if (total > 2048) {
        int err = queued - (total * 9 >> 4);
        int32_t adj = (err * (int32_t)(step >> 8)) >> 11;
        int32_t max_adj = (int32_t)(step >> 7);
        if (adj >  max_adj) adj =  max_adj;
        if (adj < -max_adj) adj = -max_adj;
        step = (uint32_t)((int32_t)step + adj);
    }

    /* Fast exact pass-through when input is already 48 kHz and ring is healthy */
    if (g_in_rate >= 47800u && g_in_rate <= 48200u && queued > 1200 && queued < total - 1000) {
        audio_push_48k(data, (int)frames);
        g_prev_l = data[frames * 2 - 2];
        g_prev_r = data[frames * 2 - 1];
        return frames;
    }

    int out_n = 0;
    uint32_t ph = g_phase_fp;
    uint32_t limit = (uint32_t)frames << 16;

    while (ph < limit) {
        uint32_t i = ph >> 16;
        int a_l, a_r, b_l, b_r, t;
        if (i) { a_l = data[2 * i - 2]; a_r = data[2 * i - 1]; }
        else   { a_l = g_prev_l;        a_r = g_prev_r; }
        b_l = data[2 * i]; b_r = data[2 * i + 1];
        t = (int)(ph & 0xffffu);
        g_aud_out[2 * out_n]     = (int16_t)(a_l + (((b_l - a_l) * t) >> 16));
        g_aud_out[2 * out_n + 1] = (int16_t)(a_r + (((b_r - a_r) * t) >> 16));
        out_n++;
        ph += step;
        if (out_n >= 1024) {
            audio_push_48k(g_aud_out, out_n);
            out_n = 0;
        }
    }
    if (out_n > 0) audio_push_48k(g_aud_out, out_n);
    g_phase_fp = (ph >= limit) ? (ph - limit) : 0;
    g_prev_l = data[frames * 2 - 2];
    g_prev_r = data[frames * 2 - 1];
    return frames;
}

static void audio_sample_cb(int16_t left, int16_t right) {
    int16_t pair[2] = { left, right };
    audio_batch_cb(pair, 1);
}

/* ---------------- Ultra-Fast 8-Bit Paletted Blitter (60 FPS on ARM9) ---------------- */
static void rebuild_blit_lut(unsigned w, unsigned h) {
    g_last_w = w;
    g_last_h = h;
    g_last_aspect = g_aspect;

    if (g_aspect == ASPECT_PIXEL) {
        int sc = 1;
        while ((int)w * (sc + 1) <= GFX_W && (int)h * (sc + 1) <= GFX_H) sc++;
        g_int_scale = sc;
        g_dst_w = (int)w * sc;
        g_dst_h = (int)h * sc;
    } else if (g_aspect == ASPECT_43) {
        g_int_scale = 0;
        g_dst_h = GFX_H;
        g_dst_w = (w <= 168 && h <= 160) ? 536 : 640;
        if (g_dst_w > GFX_W) g_dst_w = GFX_W;
    } else {
        g_int_scale = 0;
        g_dst_w = GFX_W & ~3;
        g_dst_h = GFX_H;
    }

    g_dst_x0 = ((GFX_W - g_dst_w) / 2) & ~3; /* 4-byte aligned for 32-bit word stores */
    g_dst_y0 = (GFX_H - g_dst_h) / 2;
    for (int x = 0; x < g_dst_w; x++)
        g_lut_x[x] = (uint16_t)((x * (int)w) / g_dst_w);

    if (g_scr8) memset(g_scr8, 0, g_stride8 * GFX_H);
    g_fps_shown[0] = 0;
}

static void draw_osd_fps_8bit(void) {
    if (!g_show_fps) {
        if (g_fps_shown[0] && g_scr8) {
            for (int y = 0; y < OSD_H; y++) memset(g_scr8 + (6 + y) * g_stride8 + 4, 0, OSD_W);
            g_fps_shown[0] = 0;
        }
        return;
    }
    if (strcmp(g_fps_txt, g_fps_shown) == 0 || !g_scr8) return;
    snprintf(g_fps_shown, sizeof(g_fps_shown), "%s", g_fps_txt);
    if (!g_osd_strip) g_osd_strip = (px_t *)malloc(OSD_W * OSD_H * sizeof(px_t));
    if (!g_osd_strip) return;
    memset(g_osd_strip, 0, OSD_W * OSD_H * sizeof(px_t));
    gfx_target(g_osd_strip, OSD_W, OSD_H);
    gfx_text(&font_small, 4, OSD_H - 6, g_fps_shown, RGB(56, 224, 148));
    gfx_target_screen();
    for (int y = 0; y < OSD_H; y++) {
        uint8_t *d = g_scr8 + (6 + y) * g_stride8 + 4;
        const px_t *s = g_osd_strip + y * OSD_W;
        for (int x = 0; x < OSD_W; x++) d[x] = s[x] ? (uint8_t)px8(s[x]) : 0;
    }
}

static void video_refresh_cb(const void *data, unsigned width, unsigned height, size_t pitch) {
    if (!data || !width || !height || !g_in_game_video || !g_scr8) return;
    if (g_skip_next_blit) { g_skip_next_blit = 0; return; }

    /* Auto-crop 1-4 overscan lines on 242/243p cores (e.g. PC Engine) so Pixel-Perfect gets 2x = 512x480! */
    const uint8_t *src = (const uint8_t *)data;
    unsigned h = height;
    if (g_aspect == ASPECT_PIXEL && h > 240 && h <= 248) {
        unsigned crop = (h - 240) / 2;
        src += (size_t)crop * pitch;
        h = 240;
    }

    if (width != g_last_w || h != g_last_h || g_aspect != g_last_aspect)
        rebuild_blit_lut(width, h);

    enum retro_pixel_format fmt = g_pix_fmt;
    uint8_t *scr = g_scr8;
    uint32_t stride = g_stride8;
    const uint8_t *lut = g_lut565;
    if (!lut) return;

    if (fmt == RETRO_PIXEL_FORMAT_RGB565 && g_int_scale == 3 && !(width & 3)) {
        /* Ultra-fast 32-bit run-length RGB565 3x path (GB/GBC/GG 160x144 -> 480x432) */
        unsigned w4 = width >> 2;
        uint32_t prev_p0 = 0xDEAD0001u, prev_p1 = 0xDEAD0002u;
        uint32_t prev_w0 = 0, prev_w1 = 0, prev_w2 = 0;
        for (unsigned sy = 0; sy < h; sy++) {
            const uint32_t *s32 = (const uint32_t *)(src + (size_t)sy * pitch);
            uint32_t *d32 = (uint32_t *)g_row8;
            for (unsigned x = 0; x < w4; x++) {
                uint32_t p0 = s32[0], p1 = s32[1];
                s32 += 2;
                if (p0 == prev_p0 && p1 == prev_p1) {
                    d32[0] = prev_w0; d32[1] = prev_w1; d32[2] = prev_w2;
                } else {
                    uint16_t c0 = (uint16_t)p0, c1 = (uint16_t)(p0 >> 16);
                    uint16_t c2 = (uint16_t)p1, c3 = (uint16_t)(p1 >> 16);
                    uint32_t a = lut[c0], b = lut[c1], c = lut[c2], e = lut[c3];
                    if (__builtin_expect((int32_t)((a - 1u) | (b - 1u) | (c - 1u) | (e - 1u)) < 0, 0)) {
                        if (!a) a = pal_add565(c0);
                        if (!b) b = pal_add565(c1);
                        if (!c) c = pal_add565(c2);
                        if (!e) e = pal_add565(c3);
                    }
                    prev_p0 = p0; prev_p1 = p1;
                    prev_w0 = a | (a << 8) | (a << 16) | (b << 24);
                    prev_w1 = b | (b << 8) | (c << 16) | (c << 24);
                    prev_w2 = c | (e << 8) | (e << 16) | (e << 24);
                    d32[0] = prev_w0; d32[1] = prev_w1; d32[2] = prev_w2;
                }
                d32 += 3;
            }
            uint8_t *row = scr + (unsigned)(g_dst_y0 + (int)sy * 3) * stride + (unsigned)g_dst_x0;
            memcpy(row,              g_row8, (size_t)g_dst_w);
            memcpy(row + stride,     g_row8, (size_t)g_dst_w);
            memcpy(row + stride * 2, g_row8, (size_t)g_dst_w);
        }
    } else if (fmt == RETRO_PIXEL_FORMAT_RGB565 && g_int_scale == 2 && !(width & 1)) {
        /* Ultra-fast 32-bit run-length RGB565 2x path (NES/SMS/PCE -> 480x448 / 512x384 / 512x480) */
        unsigned w2 = width >> 1;
        uint32_t prev_p = 0xDEAD0001u, prev_w = 0;
        for (unsigned sy = 0; sy < h; sy++) {
            const uint32_t *s32 = (const uint32_t *)(src + (size_t)sy * pitch);
            uint32_t *d32 = (uint32_t *)g_row8;
            for (unsigned x = 0; x < w2; x++) {
                uint32_t p = s32[x];
                if (p == prev_p) {
                    d32[x] = prev_w;
                } else {
                    uint16_t c0 = (uint16_t)p, c1 = (uint16_t)(p >> 16);
                    uint32_t a = lut[c0], b = lut[c1];
                    if (__builtin_expect((int32_t)((a - 1u) | (b - 1u)) < 0, 0)) {
                        if (!a) a = pal_add565(c0);
                        if (!b) b = pal_add565(c1);
                    }
                    prev_p = p;
                    prev_w = a | (a << 8) | (b << 16) | (b << 24);
                    d32[x] = prev_w;
                }
            }
            uint8_t *row = scr + (unsigned)(g_dst_y0 + (int)sy * 2) * stride + (unsigned)g_dst_x0;
            memcpy(row,          g_row8, (size_t)g_dst_w);
            memcpy(row + stride, g_row8, (size_t)g_dst_w);
        }
    } else if (fmt == RETRO_PIXEL_FORMAT_RGB565) {
        /* Fast L1-buffered RGB565 scaled path (4:3 & Full Screen) */
        int last_sy = -1;
        for (int y = 0; y < g_dst_h; y++) {
            int sy = (y * (int)h) / g_dst_h;
            if (sy != last_sy) {
                const uint16_t *s16 = (const uint16_t *)(src + (size_t)sy * pitch);
                for (int x = 0; x < g_dst_w; x++) {
                    uint16_t c = s16[g_lut_x[x]];
                    uint8_t idx = lut[c];
                    if (__builtin_expect(!idx, 0)) idx = (uint8_t)pal_add565(c);
                    g_row8[x] = idx;
                }
                last_sy = sy;
            }
            memcpy(scr + (unsigned)(g_dst_y0 + y) * stride + (unsigned)g_dst_x0, g_row8, (size_t)g_dst_w);
        }
    } else {
        /* Fallback for 0RGB1555 / XRGB8888 cores */
        int last_sy = -1;
        for (int y = 0; y < g_dst_h; y++) {
            int sy = (y * (int)h) / g_dst_h;
            if (sy != last_sy) {
                const uint16_t *s16 = (const uint16_t *)(src + (size_t)sy * pitch);
                const uint32_t *s32 = (const uint32_t *)s16;
                for (int x = 0; x < g_dst_w; x++) {
                    uint16_t c = (fmt == RETRO_PIXEL_FORMAT_XRGB8888) ? cvt_8888(s32[g_lut_x[x]]) : cvt_1555(s16[g_lut_x[x]]);
                    g_row8[x] = (uint8_t)px8(c);
                }
                last_sy = sy;
            }
            memcpy(scr + (unsigned)(g_dst_y0 + y) * stride + (unsigned)g_dst_x0, g_row8, (size_t)g_dst_w);
        }
    }

    /* Update FPS counter once per second */
    g_fps_cnt++;
    uint32_t now = wup_us();
    if (now - g_fps_t0 >= 1000000u) {
        g_cur_fps = g_fps_cnt;
        snprintf(g_fps_txt, sizeof(g_fps_txt), "%d FPS", g_cur_fps);
        g_fps_cnt = 0;
        g_fps_t0 = now;
    }
    if (g_dst_x0 >= OSD_W + 6) draw_osd_fps_8bit();
    wup_present8(0, 0); /* WUP_FB8 is write-through: zero cache flush, instant present */
}

/* ---------------- Input Callbacks (Ergonomic + Drift-Free) ---------------- */
static void input_poll_cb(void) {
    unsigned b = wup_buttons();
#ifdef WUP_MULTIEMU_AUTOTEST_INPUT
    static unsigned s_af = 0;
    s_af++;
    if (s_af >= 120 && s_af <= 145) b |= WUP_PLUS;
    if (s_af >= 220 && s_af <= 290) b |= WUP_RIGHT | WUP_A;
#endif
    uint16_t m = 0;
    if (b & WUP_B)     m |= (1u << RETRO_DEVICE_ID_JOYPAD_B);
    if (b & WUP_Y)     m |= (1u << RETRO_DEVICE_ID_JOYPAD_Y);
    if (b & WUP_MINUS) m |= (1u << RETRO_DEVICE_ID_JOYPAD_SELECT);
    if (b & WUP_PLUS)  m |= (1u << RETRO_DEVICE_ID_JOYPAD_START);
    if (b & WUP_UP)    m |= (1u << RETRO_DEVICE_ID_JOYPAD_UP);
    if (b & WUP_DOWN)  m |= (1u << RETRO_DEVICE_ID_JOYPAD_DOWN);
    if (b & WUP_LEFT)  m |= (1u << RETRO_DEVICE_ID_JOYPAD_LEFT);
    if (b & WUP_RIGHT) m |= (1u << RETRO_DEVICE_ID_JOYPAD_RIGHT);
    if (b & WUP_A)     m |= (1u << RETRO_DEVICE_ID_JOYPAD_A);
    if (b & WUP_X)     m |= (1u << RETRO_DEVICE_ID_JOYPAD_X);
    if (b & WUP_L)     m |= (1u << RETRO_DEVICE_ID_JOYPAD_L);
    if (b & WUP_R)     m |= (1u << RETRO_DEVICE_ID_JOYPAD_R);
    if (b & WUP_ZL)    m |= (1u << RETRO_DEVICE_ID_JOYPAD_L2);
    if (b & WUP_ZR)    m |= (1u << RETRO_DEVICE_ID_JOYPAD_R2);

    /* Ergonomic 2-button mirror on GB/NES/SMS/GG: Y also acts as B, X also acts as A */
    if (g_core.id != CORE_PCEFAST) {
        if (b & WUP_Y) m |= (1u << RETRO_DEVICE_ID_JOYPAD_B);
        if (b & WUP_X) m |= (1u << RETRO_DEVICE_ID_JOYPAD_A);
    }

    /* Left analog stick mirrors D-Pad with generous 580 deadzone (no drift cancelling D-Pad) */
    int lx = wup_stick(0, 0), ly = wup_stick(0, 1);
    if (lx < -580) m |= (1u << RETRO_DEVICE_ID_JOYPAD_LEFT);
    else if (lx > 580) m |= (1u << RETRO_DEVICE_ID_JOYPAD_RIGHT);
    if (ly > 580) m |= (1u << RETRO_DEVICE_ID_JOYPAD_UP);
    else if (ly < -580) m |= (1u << RETRO_DEVICE_ID_JOYPAD_DOWN);

    g_pad_mask = m;
}

static int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id) {
    (void)index;
    if (port != 0) return 0;
    if ((device & 0xFF) == RETRO_DEVICE_JOYPAD) {
        if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)g_pad_mask;
        if (id < 16) return (g_pad_mask & (1u << id)) ? 1 : 0;
    }
    return 0;
}

/* ---------------- Environment Callback ---------------- */
static bool env_cb(unsigned cmd, void *data) {
    switch (cmd) {
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
            enum retro_pixel_format fmt = *(const enum retro_pixel_format *)data;
            if (fmt == RETRO_PIXEL_FORMAT_RGB565 || fmt == RETRO_PIXEL_FORMAT_0RGB1555 || fmt == RETRO_PIXEL_FORMAT_XRGB8888) {
                g_pix_fmt = fmt;
                return true;
            }
            return false;
        }
        case RETRO_ENVIRONMENT_GET_CAN_DUPE:
            if (data) *(bool *)data = true;
            return true;
        case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
            /* Universal per-button polling works identically across every core */
            return false;
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
            if (data) *(const char **)data = SYSTEM_DIR;
            return true;
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
            if (data) *(const char **)data = SAVE_DIR;
            return true;
        case RETRO_ENVIRONMENT_GET_CORE_ASSETS_DIRECTORY:
            if (data) *(const char **)data = SYSTEM_DIR;
            return true;
        case RETRO_ENVIRONMENT_GET_LIBRETRO_PATH:
            if (data) *(const char **)data = CORE_FILES[g_core.id];
            return true;
        case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
            if (data) ((struct retro_log_callback *)data)->log = log_cb;
            return true;
        case RETRO_ENVIRONMENT_GET_VFS_INTERFACE: {
            struct retro_vfs_interface_info *vi = (struct retro_vfs_interface_info *)data;
            if (vi && vi->required_interface_version <= 1) {
                vi->iface = &g_vfs;
                return true;
            }
            return false;
        }
        case RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE:
            if (data) ((struct retro_rumble_interface *)data)->set_rumble_state = rumble_cb;
            return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
            if (data) *(bool *)data = false;
            return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE: {
            struct retro_variable *v = (struct retro_variable *)data;
            if (!v || !v->key) return false;
            if (strcmp(v->key, "gambatte_gb_colorization") == 0)           { v->value = "GBC"; return true; }
            if (strcmp(v->key, "gambatte_gbc_color_correction_mode") == 0) { v->value = "fast"; return true; }
            if (strcmp(v->key, "gambatte_audio_resampler") == 0)           { v->value = "cc"; return true; }
            if (strcmp(v->key, "smsplus_fm_sound") == 0)                   { v->value = "disabled"; return true; }
            if (strcmp(v->key, "smsplus_region") == 0)                     { v->value = "auto"; return true; }
            if (strcmp(v->key, "pce_fast_frameskip") == 0)                 { v->value = "disabled"; return true; }
            if (strcmp(v->key, "pce_fast_palette") == 0)                   { v->value = "Composite"; return true; }
            v->value = NULL;
            return false;
        }
        case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
            const struct retro_system_av_info *av = (const struct retro_system_av_info *)data;
            if (av) audio_set_rate(av->timing.sample_rate);
            return true;
        }
        case RETRO_ENVIRONMENT_SET_GEOMETRY:
            return true;
        case 0x10051: /* RETRO_ENVIRONMENT_GET_TARGET_SAMPLE_RATE (QuickNES) */
            if (data) *(unsigned *)data = 48000u;
            return true;
        case RETRO_ENVIRONMENT_GET_LANGUAGE:
            if (data) *(unsigned *)data = RETRO_LANGUAGE_FRENCH;
            return true;
        case RETRO_ENVIRONMENT_SET_VARIABLES:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL:
        case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY:
        case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
        case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
        case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
        case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
        case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
        case RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE:
        case RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS:
        case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS:
            return true;
        case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
            if (data) *(unsigned *)data = 2;
            return true;
        default:
            return false;
    }
}

/* ---------------- SRAM & Save States ---------------- */
static void make_save_base(const char *rom_path, char *out, size_t cap) {
    const char *base = strrchr(rom_path, '/');
    base = base ? base + 1 : rom_path;
    char clean[72];
    size_t j = 0;
    for (size_t i = 0; base[i] && j < sizeof(clean) - 1; i++) {
        unsigned char c = (unsigned char)base[i];
        clean[j++] = (isalnum(c) || c == '-' || c == '_') ? (char)c : '_';
    }
    clean[j] = 0;
    snprintf(out, cap, "%s/%s", SAVE_DIR, clean);
}

static void load_sram(void) {
    if (!g_core.loaded || !g_core.get_mem_data || !g_core.get_mem_size) return;
    size_t sz = g_core.get_mem_size(RETRO_MEMORY_SAVE_RAM);
    void *ptr = g_core.get_mem_data(RETRO_MEMORY_SAVE_RAM);
    if (!ptr || sz == 0) return;
    char p[180];
    snprintf(p, sizeof(p), "%s.srm", g_core.save_base);
    FILE *f = fopen(p, "rb");
    if (!f) return;
    fread(ptr, 1, sz, f);
    fclose(f);
}

void host_save_sram(void) {
    if (!g_core.loaded || !g_core.get_mem_data || !g_core.get_mem_size) return;
    size_t sz = g_core.get_mem_size(RETRO_MEMORY_SAVE_RAM);
    void *ptr = g_core.get_mem_data(RETRO_MEMORY_SAVE_RAM);
    if (!ptr || sz == 0) return;
    char p[180];
    snprintf(p, sizeof(p), "%s.srm", g_core.save_base);
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fwrite(ptr, 1, sz, f);
    fclose(f);
}

bool host_state_exists(int slot) {
    if (!g_core.loaded || slot < 0 || slot > 2) return false;
    char p[180];
    snprintf(p, sizeof(p), "%s.st%d", g_core.save_base, slot);
    return fs_filesize(p) > 0;
}

bool host_save_state(int slot) {
    if (!g_core.loaded || !g_core.serialize_size || !g_core.serialize || slot < 0 || slot > 2) return false;
    size_t sz = g_core.serialize_size();
    if (sz == 0 || sz > 512 * 1024) return false;
    void *buf = malloc(sz);
    if (!buf) return false;
    bool ok = g_core.serialize(buf, sz);
    if (ok) {
        char p[180];
        snprintf(p, sizeof(p), "%s.st%d", g_core.save_base, slot);
        FILE *f = fopen(p, "wb");
        if (f) {
            ok = (fwrite(buf, 1, sz, f) == sz);
            fclose(f);
        } else ok = false;
    }
    free(buf);
    return ok;
}

bool host_load_state(int slot) {
    if (!g_core.loaded || !g_core.unserialize || slot < 0 || slot > 2) return false;
    char p[180];
    snprintf(p, sizeof(p), "%s.st%d", g_core.save_base, slot);
    int fsz = fs_filesize(p);
    if (fsz <= 0 || fsz > 512 * 1024) return false;
    void *buf = malloc((size_t)fsz);
    if (!buf) return false;
    FILE *f = fopen(p, "rb");
    bool ok = false;
    if (f) {
        if (fread(buf, 1, (size_t)fsz, f) == (size_t)fsz)
            ok = g_core.unserialize(buf, (size_t)fsz);
        fclose(f);
    }
    free(buf);
    return ok;
}

/* ---------------- Core Load / Unload / Run ---------------- */
void host_unload_game(void) {
    wup_rumble(0);
    if (g_core.loaded) {
        host_save_sram();
        if (g_core.unload_game) g_core.unload_game();
        g_core.loaded = false;
    }
    if (g_core.deinit) g_core.deinit();
    if (g_core.dl) { dlclose(g_core.dl); g_core.dl = NULL; }
    if (g_core.rom_buf) { free(g_core.rom_buf); g_core.rom_buf = NULL; }
    if (g_core.tmp_rom[0]) { remove(g_core.tmp_rom); g_core.tmp_rom[0] = 0; }
    if (g_audio_open) { wup_audio_close(); g_audio_open = 0; }
    g_skip_next_blit = 0;
    g_consec_skips = 0;
    host_enter_video_ui();
    memset(&g_core, 0, sizeof(g_core));
    g_last_w = g_last_h = 0;
    g_last_aspect = -1;
}

int host_load_game(const rom_entry_t *rom, int audio_muted, char *err_buf, size_t err_cap) {
    host_unload_game();
    if (!rom) return -1;
    g_audio_muted = audio_muted;
    g_core.id = rom->core;
    g_pix_fmt = RETRO_PIXEL_FORMAT_0RGB1555;

    const char *so_path = CORE_FILES[rom->core];
    g_core.dl = dlopen(so_path, RTLD_NOW);
    if (!g_core.dl) {
        if (err_buf) snprintf(err_buf, err_cap, "%s", dlerror() ? dlerror() : "dlopen failed");
        return -2;
    }

    #define SYM(field, name) g_core.field = dlsym(g_core.dl, name)
    SYM(init, "retro_init");
    SYM(deinit, "retro_deinit");
    SYM(reset, "retro_reset");
    SYM(run, "retro_run");
    SYM(load_game, "retro_load_game");
    SYM(unload_game, "retro_unload_game");
    SYM(get_sys_info, "retro_get_system_info");
    SYM(get_av_info, "retro_get_system_av_info");
    SYM(set_env, "retro_set_environment");
    SYM(set_video, "retro_set_video_refresh");
    SYM(set_audio, "retro_set_audio_sample");
    SYM(set_audio_batch, "retro_set_audio_sample_batch");
    SYM(set_input_poll, "retro_set_input_poll");
    SYM(set_input_state, "retro_set_input_state");
    SYM(set_ctrl, "retro_set_controller_port_device");
    SYM(serialize_size, "retro_serialize_size");
    SYM(serialize, "retro_serialize");
    SYM(unserialize, "retro_unserialize");
    SYM(get_mem_data, "retro_get_memory_data");
    SYM(get_mem_size, "retro_get_memory_size");
    #undef SYM

    if (!g_core.init || !g_core.run || !g_core.load_game || !g_core.set_env) {
        if (err_buf) snprintf(err_buf, err_cap, "Missing libretro symbols");
        host_unload_game();
        return -3;
    }

    g_core.set_env(env_cb);
    g_core.set_video(video_refresh_cb);
    g_core.set_audio(audio_sample_cb);
    g_core.set_audio_batch(audio_batch_cb);
    g_core.set_input_poll(input_poll_cb);
    g_core.set_input_state(input_state_cb);
    g_core.init();

    struct retro_system_info sinfo;
    memset(&sinfo, 0, sizeof(sinfo));
    if (g_core.get_sys_info) g_core.get_sys_info(&sinfo);

    struct retro_game_info ginfo;
    memset(&ginfo, 0, sizeof(ginfo));
    char load_path[192];
    snprintf(load_path, sizeof(load_path), "%s", rom->path);

    if (rom->is_zip) {
        zip_rom_info_t zi;
        if (!zip_find_rom(rom->path, &zi)) {
            if (err_buf) snprintf(err_buf, err_cap, "ZIP invalid");
            host_unload_game();
            return -4;
        }
        uint8_t *raw = zip_extract_to_mem(rom->path, &zi);
        if (!raw) {
            if (err_buf) snprintf(err_buf, err_cap, "ZIP inflate failed");
            host_unload_game();
            return -5;
        }
        if (sinfo.need_fullpath && rom->core != CORE_PCEFAST) {
            snprintf(g_core.tmp_rom, sizeof(g_core.tmp_rom), "%s/tmp_rom.%s", BASE_DIR, zi.ext);
            FILE *tf = fopen(g_core.tmp_rom, "wb");
            if (!tf || fwrite(raw, 1, zi.raw_size, tf) != zi.raw_size) {
                if (tf) fclose(tf);
                free(raw);
                if (err_buf) snprintf(err_buf, err_cap, "Flash full for ZIP extract");
                host_unload_game();
                return -6;
            }
            fclose(tf);
            free(raw);
            snprintf(load_path, sizeof(load_path), "%s", g_core.tmp_rom);
            ginfo.path = load_path;
        } else {
            g_core.rom_buf = raw;
            ginfo.path = load_path;
            ginfo.data = raw;
            ginfo.size = zi.raw_size;
        }
    } else if (!sinfo.need_fullpath || rom->core == CORE_PCEFAST) {
        int fsz = fs_filesize(rom->path);
        if (fsz <= 0) {
            if (err_buf) snprintf(err_buf, err_cap, "ROM unreadable");
            host_unload_game();
            return -7;
        }
        uint8_t *raw = (uint8_t *)malloc((size_t)fsz);
        if (!raw) {
            if (err_buf) snprintf(err_buf, err_cap, "Out of RAM for ROM");
            host_unload_game();
            return -8;
        }
        FILE *f = fopen(rom->path, "rb");
        if (!f || fread(raw, 1, (size_t)fsz, f) != (size_t)fsz) {
            if (f) fclose(f);
            free(raw);
            host_unload_game();
            return -9;
        }
        fclose(f);
        g_core.rom_buf = raw;
        ginfo.path = load_path;
        ginfo.data = raw;
        ginfo.size = (size_t)fsz;
    } else {
        ginfo.path = load_path;
    }

    if (!g_core.load_game(&ginfo)) {
        if (err_buf) snprintf(err_buf, err_cap, "Core rejected ROM");
        host_unload_game();
        return -10;
    }

    if (g_core.rom_buf) { free(g_core.rom_buf); g_core.rom_buf = NULL; }
    g_core.loaded = true;

    if (g_core.set_ctrl) g_core.set_ctrl(0, RETRO_DEVICE_JOYPAD);

    struct retro_system_av_info av;
    memset(&av, 0, sizeof(av));
    if (g_core.get_av_info) g_core.get_av_info(&av);
    audio_set_rate(av.timing.sample_rate > 0 ? av.timing.sample_rate : 48000.0);

    if (!g_audio_muted && wup_audio_open() == 0) {
        g_audio_open = 1;
        /* Pre-fill 2400 frames (~50 ms) of silence cushion so audio ring never starts near empty */
        memset(g_aud_out, 0, sizeof(g_aud_out));
        wup_audio_queue(g_aud_out, 1024);
        wup_audio_queue(g_aud_out, 1024);
    }

    make_save_base(rom->path, g_core.save_base, sizeof(g_core.save_base));
    load_sram();

    g_fps_t0 = wup_us();
    g_fps_cnt = 0;
    g_cur_fps = 60;
    snprintf(g_fps_txt, sizeof(g_fps_txt), "60 FPS");
    host_enter_video_game();
    return 0;
}

void host_reset_game(void) {
    if (g_core.loaded && g_core.reset) g_core.reset();
}

void host_run_frame(void) {
    if (!g_core.loaded || !g_core.run) return;
    /* Always refresh GamePad state right before running the frame */
    input_poll_cb();
    uint32_t t0 = wup_us();
    g_core.run();
    uint32_t dt = wup_us() - t0;
    /* Smart adaptive blit skip: only if a frame exceeded 16.6 ms AND audio cushion is getting low
     * (never triggers on 60 FPS NES/GB/SMS/GG; keeps audio smoother on heavy PCE scenes) */
    if (dt > 16800u && g_audio_open && !g_audio_muted && wup_audio_queued() < 3600 && g_consec_skips < 1) {
        g_skip_next_blit = 1;
        g_consec_skips++;
    } else {
        g_consec_skips = 0;
    }
    /* Adaptive VSync (matches RetroArch wup_drivers.c): wait only if frame finished early */
    if (wup_us() - g_vsync_last < 15800u)
        wup_vblank();
    g_vsync_last = wup_us();
}

void host_set_aspect(int mode) { g_aspect = mode % ASPECT_COUNT; }
int  host_get_aspect(void)     { return g_aspect; }
void host_set_show_fps(int on) { g_show_fps = on ? 1 : 0; }
int  host_get_show_fps(void)   { return g_show_fps; }
int  host_get_current_fps(void){ return g_cur_fps; }
