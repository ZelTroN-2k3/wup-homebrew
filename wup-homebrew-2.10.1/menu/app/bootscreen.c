/* bootscreen: modern animated "Wii U Homebrew" boot splash & custom /config/boot.bmp loader.
 * - Adapts to Light/Dark theme and the user's chosen Accent Color.
 * - Configurable duration: 1 s / 2 s / 4 s / 6 s / Until press or touch (/config/boot_dur).
 * - Synchronized with the 1.5 s rising chime (sound_chime) and progressive HOME button LED breathing.
 * - Skippable anytime with a fresh press (A / B / + / - / HOME) or touch (ignores buttons held at boot). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bootscreen.h"
#include "menu.h"
#include "gfx.h"
#include "wup_hw.h"
#include "fs.h"

static const uint32_t boot_accent_hex[6] = {
    0x2196f3u, /* Blue */
    0x0096c8u, /* Wii U Blue */
    0xe53935u, /* Red */
    0x2e9e5bu, /* Green */
    0x8e44adu, /* Purple */
    0xf39c12u  /* Orange */
};

/* Duration table in milliseconds (0 = stay until button press or touch) */
static const int boot_dur_ms[BOOTSCREEN_DUR_COUNT] = { 1000, 2250, 4000, 6000, 0 };
static int boot_dur_cached = -1;

int bootscreen_dur_get(void) {
    if (boot_dur_cached >= 0 && boot_dur_cached < BOOTSCREEN_DUR_COUNT) return boot_dur_cached;
    boot_dur_cached = 1; /* default: 2 s */
    if (M.fs_ok) {
        uint8_t v = 1;
        if (fs_read(BOOTSCREEN_DUR_PATH, 0, &v, 1) == 1 && v < BOOTSCREEN_DUR_COUNT)
            boot_dur_cached = (int)v;
    }
    return boot_dur_cached;
}

void bootscreen_dur_set(int mode) {
    if (mode < 0 || mode >= BOOTSCREEN_DUR_COUNT) mode = 1;
    boot_dur_cached = mode;
    if (M.fs_ok) {
        uint8_t v = (uint8_t)mode;
        lfs_mkdir(&fs_lfs, "/config");
        fs_write(BOOTSCREEN_DUR_PATH, &v, 1);
    }
}

const char *bootscreen_dur_label(int mode) {
    static const char *const en[BOOTSCREEN_DUR_COUNT] = { "1 s", "2 s", "4 s", "6 s", "Until press" };
    static const char *const fr[BOOTSCREEN_DUR_COUNT] = { "1 s", "2 s", "4 s", "6 s", "Jusqu'à appui" };
    if (mode < 0 || mode >= BOOTSCREEN_DUR_COUNT) mode = 1;
    return M.cfg.lang_fr ? fr[mode] : en[mode];
}

static uint32_t boot_accent_rgb(void) {
    return boot_accent_hex[M.cfg.accent < 6 ? M.cfg.accent : 0];
}

static uint32_t rgb24_mix(uint32_t a, uint32_t b, int al) {
    if (al <= 0) return a;
    if (al >= 256) return b;
    int ar = (int)((a >> 16) & 255), ag = (int)((a >> 8) & 255), ab = (int)(a & 255);
    int br = (int)((b >> 16) & 255), bg = (int)((b >> 8) & 255), bb = (int)(b & 255);
    int r = ar + (((br - ar) * al + 128) >> 8);
    int g = ag + (((bg - ag) * al + 128) >> 8);
    int bl = ab + (((bb - ab) * al + 128) >> 8);
    return C24(r, g, bl);
}

static int clamp_i(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* Smooth cubic ease-out returning 0..256 */
static int ease_out_cubic(int t, int dur) {
    if (t <= 0) return 0;
    if (t >= dur) return 256;
    int u = 256 - (t * 256) / dur;
    int u3 = (u * u * u) >> 16;
    return 256 - u3;
}

/* Smooth quadratic ease-in-out returning 0..256 */
static int ease_in_out(int t, int dur) {
    if (t <= 0) return 0;
    if (t >= dur) return 256;
    int p = (t * 256) / dur;
    if (p < 128) return (p * p) >> 6;
    int q = 256 - p;
    return 256 - ((q * q) >> 6);
}

/* Smooth symmetric breathing wave 0..256 with given period_ms */
static int breath_wave(int ms, int period_ms) {
    int phase = ms % period_ms;
    int half = period_ms / 2;
    return phase < half ? ease_in_out(phase, half) : ease_in_out(period_ms - phase, half);
}

/* Parse & validate an uncompressed 24-bit BMP header */
static int parse_bmp_hdr(const char *path, int *out_w, int *out_h, int *out_top_down, uint32_t *out_off) {
    if (!M.fs_ok) return 0;
    uint8_t hdr[54];
    if (fs_read(path, 0, hdr, 54) != 54 || hdr[0] != 'B' || hdr[1] != 'M') return 0;
    uint32_t off = (uint32_t)hdr[10] | ((uint32_t)hdr[11] << 8) | ((uint32_t)hdr[12] << 16) | ((uint32_t)hdr[13] << 24);
    int32_t bw = (int32_t)((uint32_t)hdr[18] | ((uint32_t)hdr[19] << 8) | ((uint32_t)hdr[20] << 16) | ((uint32_t)hdr[21] << 24));
    int32_t bh_s = (int32_t)((uint32_t)hdr[22] | ((uint32_t)hdr[23] << 8) | ((uint32_t)hdr[24] << 16) | ((uint32_t)hdr[25] << 24));
    uint16_t bpp = (uint16_t)(hdr[28] | ((uint16_t)hdr[29] << 8));
    uint32_t comp = (uint32_t)hdr[30] | ((uint32_t)hdr[31] << 8) | ((uint32_t)hdr[32] << 16) | ((uint32_t)hdr[33] << 24);
    int top_down = bh_s < 0;
    int bh = top_down ? -bh_s : bh_s;
    if (bpp != 24 || comp != 0 || off < 54 || bw <= 0 || bw > GFX_W || bh <= 0 || bh > GFX_H) return 0;
    uint32_t row_bytes = ((uint32_t)bw * 3u + 3u) & ~3u;
    struct lfs_info st;
    if (lfs_stat(&fs_lfs, path, &st) || st.type == LFS_TYPE_DIR) return 0;
    if (st.size < off + row_bytes * (uint32_t)bh) return 0;
    if (out_w) *out_w = (int)bw;
    if (out_h) *out_h = bh;
    if (out_top_down) *out_top_down = top_down;
    if (out_off) *out_off = off;
    return 1;
}

int bootscreen_validate_bmp(const char *path, int *out_w, int *out_h) {
    return parse_bmp_hdr(path, out_w, out_h, NULL, NULL);
}

int bootscreen_has_custom(void) {
    return parse_bmp_hdr(BOOTSCREEN_PATH, NULL, NULL, NULL, NULL);
}

/* Progressive HOME button LED breathing synced with boot duration (total_ms == 0 -> continuous gentle breathing) */
static void boot_led_step(int ms, int total_ms, int *last_lv) {
    if (M.cfg.led_off) return;
    int lv = 0;
    if (total_ms <= 0) {
        if (ms < 650) {
            lv = (ease_out_cubic(ms, 650) * 85) >> 8;
        } else {
            int w = breath_wave(ms - 650, 2400);
            lv = 20 + ((w * 65) >> 8);
        }
    } else {
        int peak_ms = total_ms < 1400 ? total_ms / 3 : 650;
        int tail_ms = total_ms < 1400 ? total_ms / 3 : 700;
        int hold_ms = total_ms - tail_ms;
        if (ms < peak_ms) {
            lv = (ease_out_cubic(ms, peak_ms) * 90) >> 8;
        } else if (ms < hold_ms) {
            int span = hold_ms - peak_ms;
            int d = span > 0 ? (ms - peak_ms) : 0;
            lv = 90 - ((d * 20) / (span > 0 ? span : 1));
        } else if (ms < total_ms) {
            int rem = total_ms - ms;
            lv = (ease_in_out(rem, tail_ms) * 70) >> 8;
        }
    }
    lv = clamp_i(lv, 0, 100);
    if (lv != *last_lv) {
        *last_lv = lv;
        hw_home_led(lv);
    }
}

/* Check for a fresh skip button press or screen tap (never triggers on buttons held from power-on) */
static int boot_check_skip(int elapsed_ms, unsigned *held, int *t_was) {
    unsigned b = wup_buttons();
    unsigned pr = b & ~(*held);
    *held = b;
    int tx = 0, ty = 0;
    int td = wup_touch(&tx, &ty);
    int tap = td && !(*t_was);
    *t_was = td;
    if (elapsed_ms < 160) return 0;
    return ((pr & (WUP_A | WUP_B | WUP_PLUS | WUP_MINUS | WUP_HOME)) != 0) || tap;
}

/* ---- Mode 1: Custom /config/boot.bmp (up to 854x480 24-bit BMP; auto 2x scaled if <= 427x240) */
static int run_custom_bmp(int preview, int total_ms, unsigned *held, int *t_was) {
    int bw = 0, bh = 0, top_down = 0;
    uint32_t off = 0;
    if (!parse_bmp_hdr(BOOTSCREEN_PATH, &bw, &bh, &top_down, &off)) return 0;

    int scale = (bw <= GFX_W / 2 && bh <= GFX_H / 2) ? 2 : 1;
    int dw = bw * scale, dh = bh * scale;
    int ox = (GFX_W - dw) / 2, oy = (GFX_H - dh) / 2;
    uint32_t row_bytes = ((uint32_t)bw * 3u + 3u) & ~3u;

    lfs_file_t f;
    if (lfs_file_open(&fs_lfs, &f, BOOTSCREEN_PATH, LFS_O_RDONLY)) return 0;
    lfs_file_seek(&fs_lfs, &f, (lfs_soff_t)off, LFS_SEEK_SET);

    gfx_target_screen();
    rgb24_t bg_top = M.cfg.light ? C24(248, 250, 253) : C24(11, 15, 23);
    rgb24_t bg_bot = M.cfg.light ? C24(233, 238, 246) : C24(20, 27, 42);
    if (dw < GFX_W || dh < GFX_H) gfx_vgrad24(0, 0, GFX_W, GFX_H, bg_top, bg_bot);

    px_t *fb = gfx_fb();
    uint8_t rowbuf[GFX_W * 3];
    for (int y = 0; y < bh; y++) {
        if (lfs_file_read(&fs_lfs, &f, rowbuf, row_bytes) < (lfs_ssize_t)(bw * 3)) break;
        int sy = top_down ? y : (bh - 1 - y);
        int dy = oy + sy * scale;
        if (dy < 0 || dy + scale > GFX_H) continue;
        for (int x = 0; x < bw; x++) {
            uint8_t bl = rowbuf[x * 3 + 0], gr = rowbuf[x * 3 + 1], rd = rowbuf[x * 3 + 2];
            px_t p = (px_t)(((rd >> 3) << 11) | ((gr >> 2) << 5) | (bl >> 3));
            int dx = ox + x * scale;
            fb[dy * GFX_W + dx] = p;
            if (scale == 2) {
                fb[dy * GFX_W + dx + 1] = p;
                fb[(dy + 1) * GFX_W + dx] = p;
                fb[(dy + 1) * GFX_W + dx + 1] = p;
            }
        }
    }
    lfs_file_close(&fs_lfs, &f);

    sound_chime();
    gfx_present_all();
    if (preview) gfx_fade(0, 256);

    uint32_t t0 = wup_us();
    int last_led = -1;
    for (;;) {
        int ms = (int)((wup_us() - t0) / 1000u);
        if (total_ms > 0 && ms >= total_ms) break;
        boot_led_step(ms, total_ms, &last_led);
        if (boot_check_skip(ms, held, t_was)) break;
        if (preview) menu_poll();
        wup_sleep(16);
    }
    if (!M.cfg.led_off) hw_home_led(0);
    gfx_fade(256, 0);
    return 1;
}

/* ---- Mode 2: Built-in Animated "Wii U Homebrew" Boot-Screen */
#define LOGO_W 136
#define LOGO_H 100

/* Build a 4x4 supersampled rounded "U" tile sprite (RGB565 + A8) with subtle vertical accent sheen */
static uint8_t *build_logo_sprite(uint32_t ac24) {
    uint8_t *buf = (uint8_t *)malloc(LOGO_W * LOGO_H * 3);
    if (!buf) return NULL;
    px_t *rgb = (px_t *)buf;
    uint8_t *alp = buf + LOGO_W * LOGO_H * 2;

    uint32_t ac_hi = rgb24_mix(ac24, C24(255, 255, 255), 42);
    uint32_t ac_lo = rgb24_mix(ac24, C24(0, 0, 0), 24);
    const float rad = 22.0f;
    const float cx = LOGO_W * 0.5f;
    const float r = 24.5f;
    const float s = 7.6f;
    const float yc = 43.0f;

    for (int y = 0; y < LOGO_H; y++) {
        px_t row_c = TO565(rgb24_mix(ac_hi, ac_lo, (y * 256) / (LOGO_H - 1)));
        for (int x = 0; x < LOGO_W; x++) {
            int in = 0;
            for (int sy = 0; sy < 4; sy++) {
                float fy = y + (sy + 0.5f) * 0.25f;
                float qy = fy < rad ? rad : (fy > LOGO_H - rad ? LOGO_H - rad : fy);
                float dqy = fy - qy;
                for (int sx = 0; sx < 4; sx++) {
                    float fx = x + (sx + 0.5f) * 0.25f;
                    float qx = fx < rad ? rad : (fx > LOGO_W - rad ? LOGO_W - rad : fx);
                    float dqx = fx - qx;
                    if (dqx * dqx + dqy * dqy > rad * rad) continue;
                    float dx = fx - cx;
                    float dy = fy - yc;
                    float u = (fy <= yc) ? ((dx < 0 ? -dx : dx) - r) : (__builtin_sqrtf(dx * dx + dy * dy) - r);
                    if ((u < 0 ? -u : u) <= s) continue;
                    in++;
                }
            }
            rgb[y * LOGO_W + x] = row_c;
            alp[y * LOGO_W + x] = (uint8_t)((in * 255) / 16);
        }
    }
    return buf;
}

static void blit_logo_alpha(const uint8_t *sprite, int ox, int oy, int alpha) {
    if (!sprite || alpha <= 0) return;
    if (alpha > 256) alpha = 256;
    const px_t *src = (const px_t *)sprite;
    const uint8_t *alp = sprite + LOGO_W * LOGO_H * 2;
    px_t *fb = gfx_fb();
    for (int y = 0; y < LOGO_H; y++) {
        int dy = oy + y;
        if (dy < 0 || dy >= GFX_H) continue;
        px_t *row = fb + dy * GFX_W;
        const px_t *srow = src + y * LOGO_W;
        const uint8_t *arow = alp + y * LOGO_W;
        for (int x = 0; x < LOGO_W; x++) {
            int dx = ox + x;
            if (dx < 0 || dx >= GFX_W) continue;
            int a = (arow[x] * alpha) >> 8;
            if (a <= 0) continue;
            row[dx] = (a >= 255) ? srow[x] : gfx_mix(row[dx], srow[x], a);
        }
    }
}

static void run_animated(int preview, int total_ms, unsigned *held, int *t_was) {
    int light = M.cfg.light != 0;
    int hold_mode = total_ms <= 0;
    uint32_t ac24 = boot_accent_rgb();
    px_t ac565 = TO565(ac24);
    px_t ac_bright = TO565(rgb24_mix(ac24, C24(255, 255, 255), 110));

    rgb24_t bg_top = light ? C24(250, 251, 254) : C24(11, 15, 23);
    rgb24_t bg_bot = light ? C24(231, 237, 247) : C24(22, 30, 46);
    rgb24_t bg_mid = rgb24_mix(bg_top, bg_bot, 145);
    rgb24_t title_ink = light ? C24(26, 29, 36) : C24(244, 246, 250);
    rgb24_t sub_ink = light ? C24(90, 100, 118) : C24(148, 163, 184);
    rgb24_t pill_bg = light ? rgb24_mix(bg_bot, ac24, 28) : rgb24_mix(C24(24, 34, 52), ac24, 34);
    rgb24_t track_bg = light ? C24(206, 215, 228) : C24(38, 49, 68);

    uint8_t *logo = build_logo_sprite(ac24);

    char ver_txt[48];
    snprintf(ver_txt, sizeof ver_txt, "wup-homebrew  v%s", MENU_VERSION);
    int ver_w = gfx_text_w(&font_body, ver_txt);
    int pill_w = ver_w + 36;
    if (pill_w < 190) pill_w = 190;
    const char *hint_txt = hold_mode
        ? (M.cfg.lang_fr ? "Appuyez sur A ou touchez pour continuer" : "Press A or touch to continue")
        : (M.cfg.lang_fr ? "Appuyez sur A ou touchez pour passer" : "Press A or touch to skip");

    const int cx = GFX_W / 2;
    const int logo_cy = 176;
    int last_led = -1;
    int first_frame = 1;
    uint32_t t0 = 0;

    for (;;) {
        int real_ms = first_frame ? 0 : (int)((wup_us() - t0) / 1000u);
        if (!first_frame && !hold_mode && real_ms >= total_ms) break;

        /* For short durations (e.g. 1 s), speed up the intro timeline so all elements settle cleanly */
        int ms = (!hold_mode && total_ms < 2250) ? (real_ms * 2250) / total_ms : real_ms;

        gfx_target_screen();
        gfx_vgrad24(0, 0, GFX_W, GFX_H, bg_top, bg_bot);

        /* Soft radial ambient glow behind the emblem */
        int glow_a = ease_out_cubic(ms, 700);
        if (glow_a > 0) {
            int pulse = (hold_mode && ms > 1200) ? ((breath_wave(real_ms - 1200, 3200) * 6) >> 8) : 0;
            gfx_circle(cx, logo_cy, 112 + pulse, ac565, (glow_a * (light ? 13 : 18)) >> 8);
            gfx_circle(cx, logo_cy, 78 + pulse / 2, ac565, (glow_a * (light ? 16 : 22)) >> 8);
        }

        /* Expanding Wii U-style translucent accent halo rings */
        if (ms >= 80 && ms < 1680) {
            int p = ease_out_cubic(ms - 80, 1600);
            int rad = 58 + ((p * 118) >> 8);
            int a = ((256 - p) * (light ? 26 : 34)) >> 8;
            if (a > 1) gfx_circle(cx, logo_cy, rad, ac565, a);
        }
        if (ms >= 300 && ms < 2000) {
            int p = ease_out_cubic(ms - 300, 1700);
            int rad = 46 + ((p * 156) >> 8);
            int a = ((256 - p) * (light ? 18 : 24)) >> 8;
            if (a > 1) gfx_circle(cx, logo_cy, rad, ac565, a);
        }

        /* Big anti-aliased rounded "U" emblem gliding up smoothly */
        int lp = ease_out_cubic(ms, 560);
        int logo_y = (logo_cy - LOGO_H / 2) + (((256 - lp) * 22) >> 8);
        int logo_x = cx - LOGO_W / 2;
        if (lp > 16) {
            gfx_shadow(logo_x, logo_y + 4, LOGO_W, LOGO_H, 22, 16, (lp * (light ? 44 : 88)) >> 8);
        }
        if (logo) {
            blit_logo_alpha(logo, logo_x, logo_y, lp);
        } else {
            gfx_rrect(logo_x, logo_y, LOGO_W, LOGO_H, 22, ac565, lp);
        }

        /* Main title "Homebrew Menu" */
        if (ms >= 150) {
            int tp = ease_out_cubic(ms - 150, 560);
            int ty = 290 + (((256 - tp) * 14) >> 8);
            px_t tc = TO565(rgb24_mix(bg_mid, title_ink, tp));
            gfx_text_c(&font_big, cx, ty, "Homebrew Menu", tc);
        }

        /* Sleek expanding accent bar + sweeping light glint (repeats softly in hold/long mode) */
        if (ms >= 280) {
            int bp = ease_out_cubic(ms - 280, 620);
            int bw = (224 * bp) >> 8;
            if (bw >= 4) {
                int bx = cx - bw / 2;
                gfx_rrect(bx, 312, bw, 4, 2, TO565(track_bg), 220);
                gfx_rrect(bx, 312, bw, 4, 2, ac565, 200);
                if (ms >= 620 && bw > 64) {
                    int glint_t = (ms - 620) % 2800;
                    if (glint_t <= 1030) {
                        int sp = ease_in_out(glint_t, 1030);
                        int gw = 60;
                        int gx = bx + (((bw - gw) * sp) >> 8);
                        gfx_rrect(gx, 312, gw, 4, 2, ac_bright, 235);
                    }
                }
            }
        }

        /* Version pill badge ("wup-homebrew  v2.10.12") */
        if (ms >= 420) {
            int vp = ease_out_cubic(ms - 420, 540);
            int py = 338 + (((256 - vp) * 10) >> 8);
            gfx_rrect(cx - pill_w / 2, py, pill_w, 34, 17, TO565(pill_bg), (vp * 230) >> 8);
            px_t vc = TO565(rgb24_mix(pill_bg, sub_ink, vp));
            gfx_text_c(&font_body, cx, py + 23, ver_txt, vc);
        }

        /* Bottom prompt (gently breathes when waiting for input in hold mode) */
        if (ms >= 760) {
            int hp = ease_out_cubic(ms - 760, 500);
            int alpha = (hp * (hold_mode ? 200 : 130)) >> 8;
            if (hold_mode && ms > 1260) {
                int bwv = breath_wave(real_ms - 1260, 2200);
                alpha = 95 + ((bwv * 140) >> 8);
            }
            px_t hc = TO565(rgb24_mix(bg_bot, hold_mode ? title_ink : sub_ink, alpha));
            gfx_text_c(&font_small, cx, 448, hint_txt, hc);
        }

        if (first_frame) {
            first_frame = 0;
            sound_chime();
            gfx_present_all();             /* cold boot: triggers libwup's smooth fade_in_now() */
            if (preview) gfx_fade(0, 256); /* preview: explicit hardware gamma fade-in */
            t0 = wup_us();
        } else {
            gfx_present_all();
        }

        real_ms = (int)((wup_us() - t0) / 1000u);
        boot_led_step(real_ms, total_ms, &last_led);
        if (boot_check_skip(real_ms, held, t_was)) break;
        if (preview) menu_poll();
        wup_sleep(hold_mode && real_ms > 2250 ? 24 : 12);
    }

    free(logo);
    if (!M.cfg.led_off) hw_home_led(0);
    gfx_fade(256, 0);
}

void bootscreen_run(int preview) {
    if (preview) {
        gfx_fade(256, 0);
    } else {
        wup_screen();                      /* ensure RGB565 layer is active before LVGL */
    }
    unsigned held = wup_buttons();         /* ignore buttons already held from power-on (e.g. A for early hook) */
    int tx = 0, ty = 0;
    int t_was = wup_touch(&tx, &ty);
    int total_ms = boot_dur_ms[bootscreen_dur_get()];

    if (bootscreen_has_custom()) {
        if (run_custom_bmp(preview, total_ms, &held, &t_was)) return;
    }
    run_animated(preview, total_ms, &held, &t_was);
}
