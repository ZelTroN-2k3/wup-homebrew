/* pf_wup.c: Native Wii U GamePad (libwup) platform layer for Duke Nukem 1 (Techbot).
 *  - Video : 854x480 RGB565 with 16:9 Widescreen (426x200 -> 854x480 edge-to-edge!),
 *            60 FPS smooth motion interpolation, Slim Overlay / Slim Fixed / Classic HUD,
 *            and Classic 4:3 (320x200 -> 768x480).
 *  - Audio : 48 kHz stereo dedicated thread (Enhanced 6-voice Improved/Hi-Fi synth +
 *            Original PC-speaker square wave) + GamePad haptic rumble.
 *  - Input : D-Pad + Left Stick, B Jump, Y/X/ZR Fire, A Confirm, B Back, L QuickSave,
 *            R QuickLoad, MINUS Toggle HUD/Aspect, PLUS Menu (ESC), HOME Clean Exit.
 *  - Saves : Read-only Ep1 Shareware files from embedded /rom/, saves/config in /save/duke1/. */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wup.h"
#include "dn1.h"
#include "port.h"

WUP_APP("Duke Nukem 1");

extern int wup_vfs_has_rom(const char *name);

/* Techbot globals expected by core */
int pf_headless = 0;
int pf_joy_x = 0, pf_joy_y = 0;

/* Quit / Restart jump buffer */
static jmp_buf exit_jb;
static int exit_jb_armed = 0;
static int want_restart = 0;

/* Timing: 1193182 / 8273 Hz (~144.226 Hz -> 6933.5 us per PIT tick) */
#define TICK_US 6934u
static uint32_t next_tick_us = 0;
static uint32_t last_present_us = 0;
static uint32_t frame_shown_us = 0;
static unsigned frame_serial_seen = 0;
static unsigned frame_serial_shown = ~0u;

/* Rumble */
static uint32_t rumble_until_ms = 0;
static int rumble_on = 0;

void wup_duke_rumble(int ms) {
    if (ms <= 0) return;
    uint32_t until = (wup_us() / 1000u) + (uint32_t)ms;
    if ((int32_t)(until - rumble_until_ms) > 0) rumble_until_ms = until;
    if (!rumble_on) { rumble_on = 1; wup_rumble(1); }
}

static void rumble_tick(void) {
    if (rumble_on && (int32_t)((wup_us() / 1000u) - rumble_until_ms) >= 0) {
        rumble_on = 0; rumble_until_ms = 0; wup_rumble(0);
    }
}

/* ---------------- File Path Router (/rom/ for Ep1 assets, /save/duke1/ for saves/cfg) ---------------- */
const char *game_path(const char *name) {
    static char buf[128];
    if (!name) return "/save/duke1/unknown";
    if (wup_vfs_has_rom(name)) {
        const char *sl = strrchr(name, '/');
        snprintf(buf, sizeof buf, "/rom/%s", sl ? sl + 1 : name);
    } else {
        const char *sl = strrchr(name, '/');
        snprintf(buf, sizeof buf, "/save/duke1/%s", sl ? sl + 1 : name);
    }
    return buf;
}

/* ---------------- Audio (48 kHz Stereo Dedicated Thread) ---------------- */
#define AUD_SLICE 480 /* 10 ms at 48 kHz */
#define SPK_Q     64
static volatile uint16_t spk_div = 0;
static uint16_t spk_q[SPK_Q];
static volatile int spk_head = 0, spk_tail = 0;
static volatile int aud_running = 0;
static int aud_hw_open = 0;
static int aud_muted = 0;
static int aud_thr = -1;
static int aud_sem = -1;

void pf_speaker(uint16_t div) { spk_div = div; }
void pf_audio_lock(void)   { if (aud_sem > 0) wup_sem_wait(aud_sem, -1); }
void pf_audio_unlock(void) { if (aud_sem > 0) wup_sem_signal(aud_sem); }

static void spk_tick(void) {
    int h = spk_head;
    if (h - spk_tail >= SPK_Q) return;
    spk_q[h & (SPK_Q - 1)] = spk_div;
    spk_head = h + 1;
}

static void audio_thread_fn(void *arg) {
    (void)arg;
    static int16_t mono[AUD_SLICE];
    static int16_t stereo[AUD_SLICE * 2];
    static uint32_t ph = 0, inc = 0;
    static int left = 0;
    int burst = 0;

    while (aud_running) {
        if (!aud_hw_open || aud_muted) { wup_thread_sleep(12); continue; }
        if (wup_audio_queued() > 2400 || wup_audio_room() < AUD_SLICE) {
            burst = 0; wup_thread_sleep(4); continue;
        }

        if (port_sound_mixing()) {
            spk_tail = spk_head;
            if (!port_sound_busy()) {
                memset(stereo, 0, sizeof stereo);
                wup_audio_queue(stereo, AUD_SLICE);
                wup_thread_sleep(6);
                continue;
            }
            pf_audio_lock();
            port_sound_render(mono, AUD_SLICE, 48000);
            pf_audio_unlock();
            for (int i = 0; i < AUD_SLICE; i++) {
                stereo[2 * i] = mono[i];
                stereo[2 * i + 1] = mono[i];
            }
        } else {
            /* Original single-voice PC Speaker square wave */
            for (int i = 0; i < AUD_SLICE; i++) {
                if (left <= 0) {
                    int t = spk_tail, have = spk_head - t;
                    if (have > 12) { t += have - 4; have = 4; }
                    uint16_t d = 0;
                    if (have > 0) { d = spk_q[t & (SPK_Q - 1)]; spk_tail = t + 1; }
                    else d = spk_div;
                    inc = (d >= 120) ? (uint32_t)(106758272089ULL / (uint64_t)d) : 0u;
                    left = 333;
                }
                left--;
                int16_t smp = 0;
                if (inc && sound_enabled && cfg.volume > 0) {
                    ph += inc;
                    smp = (int16_t)(((ph & 0x80000000u) ? 3200 : -3200) * cfg.volume / 5);
                }
                stereo[2 * i] = smp;
                stereo[2 * i + 1] = smp;
            }
        }
        wup_audio_queue(stereo, AUD_SLICE);
        if (++burst >= 2) { burst = 0; wup_thread_sleep(2); }
    }
}

static void audio_start(int muted) {
    aud_muted = muted;
    aud_sem = wup_sem_new(1, 1);
    aud_hw_open = (!muted && wup_audio_open() == 0) ? 1 : 0;
    aud_running = 1;
    aud_thr = wup_thread_start(audio_thread_fn, NULL, 8192, 1);
}

static void audio_stop(void) {
    if (rumble_on) { wup_rumble(0); rumble_on = 0; }
    if (aud_running) {
        aud_running = 0;
        if (aud_thr >= 0) { wup_thread_join(aud_thr, 1000); aud_thr = -1; }
    }
    if (aud_hw_open) { wup_audio_close(); aud_hw_open = 0; }
    if (aud_sem > 0) { wup_sem_free(aud_sem); aud_sem = -1; }
}

/* ---------------- Video: Fast RGB565 Renderer (16:9 Widescreen 426x200 -> 854x480!) ---------------- */
#define WUP_WIDE_W 426  /* 426 x 200 -> exact 16:9 aspect matching 854x480 (2x horiz, 2.4x vert) */

static int want_wide(void) { return cfg.mode == MODE_ENHANCED && cfg.widescreen != ASPECT_CLASSIC; }
static int want_imm(void)  { return cfg.mode == MODE_ENHANCED && cfg.hud != HUD_CLASSIC; }
static int cur_wide_w(void){ return want_wide() ? WUP_WIDE_W : 320; }
static int play_w(int w)   { return want_imm() ? w : (w - 112); }
static int imm_h(void)     { return cfg.hud == HUD_IMMERSIVE_ALT ? hud_bar_top() : 200; }

static void update_view(void) {
    int w = cur_wide_w();
    dl_set_view(want_wide() || want_imm(), play_w(w), want_imm() ? imm_h() : 160);
}

static px_t rgb24_to_565(uint32_t c) {
    return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255);
}

/* Cached scaling LUTs for zero-division inner loop */
static int      lut_src_w = 0, lut_dst_w = 0, lut_dst_x0 = 0;
static uint16_t lut_x[GFX_W];
static uint16_t lut_y[GFX_H];
static int      lut_y_init = 0;

static void ensure_luts(int sw) {
    if (!lut_y_init) {
        for (int y = 0; y < GFX_H; y++) lut_y[y] = (uint16_t)((y * 200) / GFX_H);
        lut_y_init = 1;
    }
    int dw = (sw > 320) ? GFX_W : 768; /* 16:9 fills 854x480; 4:3 centers at 768x480 */
    int dx0 = (GFX_W - dw) / 2;
    if (sw == lut_src_w && dw == lut_dst_w) return;
    lut_src_w = sw; lut_dst_w = dw; lut_dst_x0 = dx0;
    for (int x = 0; x < dw; x++) lut_x[x] = (uint16_t)((x * sw) / dw);
}

static void blit_indexed_to_screen(const uint8_t *idx, int sw, const uint8_t *bd) {
    px_t pal[16];
    for (int i = 0; i < 16; i++) pal[i] = rgb24_to_565(ega_rgb(ega_palette[i]));
    px_t bg = (want_wide() || want_imm()) ? pal[0] : 0;

    ensure_luts(sw);
    px_t *fb = gfx_fb();
    int dw = lut_dst_w, dx0 = lut_dst_x0;

    /* Play area bounds in source coordinates (for backdrop index 16) */
    int px0 = want_imm() ? 0 : 16;
    int py0 = want_imm() ? 0 : 16;
    int pw  = play_w(sw);
    int ph  = want_imm() ? imm_h() : 160;
    if (pw < 1) pw = 1;
    if (ph < 1) ph = 1;

    /* Precompute backdrop X lookup when backdrop is active */
    static uint8_t bd_lx[WUP_WIDE_W];
    if (bd) {
        for (int x = 0; x < sw; x++) {
            int bx = ((x - px0) * 208) / pw;
            if (bx < 0) bx = 0; else if (bx > 207) bx = 207;
            bd_lx[x] = (uint8_t)bx;
        }
    }

    int prev_sy = -1;
    for (int y = 0; y < GFX_H; y++) {
        px_t *dp = fb + y * GFX_W;
        int sy = lut_y[y];
        if (sy == prev_sy) {
            /* Fast vertical duplicate from previous rendered line */
            memcpy(dp, fb + (y - 1) * GFX_W, GFX_W * sizeof(px_t));
            continue;
        }
        prev_sy = sy;

        /* Side pillarbox bars (4:3 Classic mode only) */
        if (dx0 > 0) {
            for (int x = 0; x < dx0; x++) dp[x] = bg;
            for (int x = dx0 + dw; x < GFX_W; x++) dp[x] = bg;
        }

        const uint8_t *sr = idx + sy * sw;
        const uint8_t *bdr = NULL;
        if (bd) {
            int by = ((sy - py0) * 160) / ph;
            if (by < 0) by = 0; else if (by > 159) by = 159;
            bdr = bd + by * 208;
        }
        px_t *out = dp + dx0;
        if (bdr) {
            for (int x = 0; x < dw; x++) {
                int sx = lut_x[x];
                uint8_t c = sr[sx];
                out[x] = (c >= 16u) ? pal[bdr[bd_lx[sx]] & 15u] : pal[c];
            }
        } else {
            for (int x = 0; x < dw; x++) {
                out[x] = pal[sr[lut_x[x]] & 15u];
            }
        }
    }

    gfx_present_all();
    last_present_us = wup_us();
}

/* Shared indexed scratch buffer (85 KB instead of 4 separate buffers) */
static uint8_t shared_idx[WUP_WIDE_W * 200];

static int compose_wide(double alpha, int overlay) {
    static uint8_t bd[208 * 160];
    int w = cur_wide_w();
    if ((w <= 320 && !want_imm()) || !(dl_frame_ready() || port_level_intro)) return 0;
    if (dl_view_w != play_w(w) || dl_immersive != want_imm() || (want_imm() && dl_view_h != imm_h())) {
        update_view();
    }
    dl_ext_bd2 = 0;
    if (!dl_compose_wide(alpha, overlay, shared_idx, w)) return 0;
    dl_backdrop(bd);
    blit_indexed_to_screen(shared_idx, w, bd);
    return 1;
}

static int text_page_wide(const uint8_t *page) {
    uint8_t t[256];
    int w = cur_wide_w();
    if (!want_wide() || port_in_play || port_text_tile < 0 || w <= 320 || ega_display_page != 0) return 0;
    ed_tile((uint16_t)port_text_tile, t);
    int off = (w - 320) / 2;
    /* Copy backwards in-place from 320*200 (in shared_idx) into w*200 (in shared_idx) safely */
    for (int y = 199; y >= 0; y--) {
        for (int x = w - 1; x >= 0; x--) {
            int px = x - off;
            shared_idx[y * w + x] = (px >= 0 && px < 320) ? page[y * 320 + px]
                                                          : t[(y & 15) * 16 + (((px % 16) + 16) & 15)];
        }
    }
    blit_indexed_to_screen(shared_idx, w, NULL);
    return 1;
}

void pf_present(void) {
    if (compose_wide(1.0, 1)) return;
    ega_present_indexed(shared_idx, ega_display_page);
    if (text_page_wide(shared_idx)) return;
    blit_indexed_to_screen(shared_idx, 320, NULL);
}

static void present_smooth(uint32_t now_us) {
    uint32_t period_us = 16667u; /* 60 Hz */
    if (dl_serial() != frame_serial_seen) {
        frame_serial_seen = dl_serial();
        frame_shown_us = now_us;
    }
    if (!cfg.smooth && frame_serial_shown == frame_serial_seen) return;
    frame_serial_shown = frame_serial_seen;
    uint32_t full_us = (uint32_t)(game_speed + 9) * TICK_US;
    double alpha = 1.0;
    if (cfg.smooth && full_us > period_us) {
        alpha = (double)(now_us - frame_shown_us) / (double)(full_us - period_us);
        if (alpha < 0.0) alpha = 0.0;
        if (alpha > 1.0) alpha = 1.0;
    }
    if (compose_wide(alpha, 0)) return;
    ega_present_indexed(shared_idx, ega_display_page);
    if (!dl_render(alpha, shared_idx)) { pf_present(); return; }
    blit_indexed_to_screen(shared_idx, 320, NULL);
}

/* ---------------- GamePad Input -> PC/XT Set-1 Scancodes ---------------- */
/* Key bindings in game:
 *  D-Pad / Left Stick -> Up (0x48), Down (0x50), Left (0x4B), Right (0x4D)
 *  B / A (game)       -> Jump (key_bind[4], default Ctrl 0x1D)
 *  Y / X / ZR (game)  -> Fire (key_bind[5], default Alt  0x38)
 *  A (menu / yesno)   -> Enter (0x1C) / 'Y' (0x15)
 *  B (menu / yesno)   -> Esc   (0x01) / 'N' (0x31)
 *  PLUS               -> Menu  (Esc 0x01)
 *  MINUS              -> Toggle HUD (Tab -> port_hud_request)
 *  L / R              -> QuickSave / QuickLoad
 *  HOME               -> Clean exit to Homebrew Menu */
static uint8_t key_state[128];

static void set_sc(uint8_t sc, int down) {
    if (sc == 0 || sc >= 128) return;
    if (key_state[sc] == (uint8_t)(down ? 1 : 0)) return;
    key_state[sc] = (uint8_t)(down ? 1 : 0);
    keyboard_isr(down ? sc : (uint8_t)(sc | 0x80u));
}

static unsigned prev_btn = 0;
static int prev_touch = 0;
static int last_ctx = -1;

static void release_all_keys(void) {
    for (int sc = 1; sc < 128; sc++) {
        if (key_state[sc]) set_sc((uint8_t)sc, 0);
    }
}

static void poll_input(void) {
    unsigned b = wup_buttons();
    unsigned pressed = b & ~prev_btn;
    prev_btn = b;

    if (pressed & WUP_HOME) {
        pf_exit(0);
    }

    int ctx = ui_context;
    if (ctx != last_ctx) {
        release_all_keys();
        last_ctx = ctx;
    }

    /* Left Stick -> D-Pad directions */
    int sx = wup_stick(0, 0), sy = wup_stick(0, 1);
    int up    = ((b & WUP_UP)    != 0) || (sy >  420);
    int down  = ((b & WUP_DOWN)  != 0) || (sy < -420);
    int left  = ((b & WUP_LEFT)  != 0) || (sx < -420);
    int right = ((b & WUP_RIGHT) != 0) || (sx >  420);

    /* Touchscreen: tap during intro/menus = Confirm (Enter), top-left = Menu, top-right = HUD */
    int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
    int tap = (td && !prev_touch);
    prev_touch = td;

    if (ctx == UI_CTX_GAME && port_in_play) {
        set_sc(key_bind[0] ? key_bind[0] : 0x48, up);
        set_sc(key_bind[1] ? key_bind[1] : 0x50, down);
        set_sc(key_bind[2] ? key_bind[2] : 0x4B, left);
        set_sc(key_bind[3] ? key_bind[3] : 0x4D, right);
        /* B or A jumps; Y, X or ZR fires */
        int jump = ((b & (WUP_B | WUP_A)) != 0);
        int fire = ((b & (WUP_Y | WUP_X | WUP_ZR)) != 0);
        set_sc(key_bind[4] ? key_bind[4] : 0x1D, jump);
        set_sc(key_bind[5] ? key_bind[5] : 0x38, fire);
        set_sc(0x01, ((b & WUP_PLUS) != 0) || (tap && tx < 160 && ty < 80));

        if (pressed & WUP_L)     port_qs_request = 1;
        if (pressed & WUP_R)     port_qs_request = 2;
        if ((pressed & WUP_MINUS) || (tap && tx > GFX_W - 160 && ty < 80)) {
            port_hud_request = 1;
        }
        if (pressed & WUP_ZL) {
            /* Quick toggle 16:9 Widescreen <-> 4:3 Classic */
            cfg.widescreen = (cfg.widescreen == ASPECT_CLASSIC) ? ASPECT_16_9 : ASPECT_CLASSIC;
            update_view();
            cfg_save(game_path(PORT_CFG_FILE));
        }
    } else if (ctx == UI_CTX_YESNO) {
        set_sc(0x15, ((b & WUP_A) != 0) || (tap && tx < GFX_W / 2));  /* Y */
        set_sc(0x31, ((b & (WUP_B | WUP_PLUS)) != 0) || (tap && tx >= GFX_W / 2)); /* N */
    } else {
        /* UI_CTX_MENU (title, main menu, options, save picker, intro cards) */
        set_sc(0x48, up);
        set_sc(0x50, down);
        set_sc(0x4B, left);
        set_sc(0x4D, right);
        set_sc(0x1C, ((b & WUP_A) != 0) || tap);               /* Enter = confirm */
        set_sc(0x01, ((b & (WUP_B | WUP_PLUS)) != 0));         /* Esc   = back */
    }

    if (b || td) {
        input_device = DEV_PAD;
        pad_style = PAD_STYLE_XBOX; /* matches Wii U GamePad A=OK / B=Back prompts */
    }
}

/* ---------------- Techbot Platform Hooks ---------------- */
void pf_service(void) {
    uint32_t now = wup_us();
    rumble_tick();
    poll_input();

    int n = 0;
    while ((int32_t)(now - next_tick_us) >= 0 && n < 12) {
        timer_isr();
        spk_tick();
        next_tick_us += TICK_US;
        n++;
    }
    if ((int32_t)(now - next_tick_us) >= (int32_t)(TICK_US * 8u)) {
        next_tick_us = now;
    }

    if (dl_waiting && dl_active()) {
        if ((int32_t)(now - last_present_us) >= 16000) {
            present_smooth(now);
        } else {
            wup_sleep(1);
        }
        return;
    }

    if ((int32_t)(now - last_present_us) >= 16667 && !dl_owns_screen()) {
        pf_present();
    }
    if (n == 0) wup_sleep(1);
}

void pf_delay_ms(unsigned ms) {
    uint32_t end = wup_us() + ms * 1000u;
    while ((int32_t)(wup_us() - end) < 0) pf_service();
}

int  pf_joystick_buttons(void) { return 0xFF; }
void pf_frame_hook(void)       {}
void pf_test_midframe(void)    {}
void pf_apply_settings(void)   { update_view(); }
int  pf_pad_connected(void)    { return 1; }
int  pf_pad_capture(void)      { return -1; }

void pf_restart(void) {
    want_restart = 1;
    if (exit_jb_armed) longjmp(exit_jb, 2);
}

void pf_exit(int code) {
    (void)code;
    want_restart = 0;
    if (exit_jb_armed) longjmp(exit_jb, 1);
    audio_stop();
    exit(0);
}

/* ---------------- Entry Point ---------------- */
int main(void) {
    const wup_handoff_t *ho = wup_handoff();
    int muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;

    wup_screen();
    gfx_fill(0, 0, GFX_W, GFX_H, 0);
    gfx_present_all();

    if (wup_fs_ok()) {
        lfs_mkdir(&fs_lfs, "/save");
        lfs_mkdir(&fs_lfs, "/save/duke1");
    }

    /* Wii U GamePad Enhanced defaults: 16:9 Widescreen + Slim Overlay HUD + 60 FPS Smooth + Improved Audio */
    cfg_defaults();
    cfg.mode       = MODE_ENHANCED;
    cfg.widescreen = ASPECT_16_9;
    cfg.hud        = HUD_IMMERSIVE;
    cfg.smooth     = 60;
    cfg.sound      = SND_HIFI;
    cfg.volume     = 5;
    cfg.episode    = 1;
    cfg_load(game_path(PORT_CFG_FILE));

    input_device = DEV_PAD;
    pad_style    = PAD_STYLE_XBOX;

    if (!exe_load(game_path("DN1.EXE"))) {
        gfx_text_c(&font_title, GFX_W / 2, GFX_H / 2, "Erreur: DN1.EXE introuvable", RGB(255, 90, 90));
        gfx_present_all();
        wup_sleep(2000);
        return 1;
    }

    update_view();
    audio_start(muted);
    next_tick_us = wup_us();
    last_present_us = next_tick_us;
    port_card_hold = 145; /* 1.0 s for Apogee intro cards (skip anytime with A/tap) */

    char *gargv[2] = { "dn1", NULL };
    exit_jb_armed = 1;
    if (setjmp(exit_jb) == 0) {
        game_main(1, gargv);
    }
    exit_jb_armed = 0;

    audio_stop();
    return 0;
}
