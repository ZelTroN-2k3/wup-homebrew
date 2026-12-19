/* id_sd_wup.c: Native 48 kHz stereo audio thread + DBOPL OPL2 + PC Speaker + PIT timer
 *              backend for Commander Keen 4 (Omnispeak) on Wii U GamePad.
 *  - Synthesizes OPL2 AdLib music/SFX & PC Speaker at 24 kHz mono, 2x linear-upsampled to
 *    48 kHz stereo (480 frames = 10 ms slices) for wup_audio_queue().
 *  - Drives SDL_t0Service() at the exact PIT divisor so music tempo (560 Hz) and game clock
 *    (70 Hz sd_timeCount) match original DOS hardware, even if audio is muted. */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "wup.h"
#include "wup_keen.h"

#include "id_sd.h"
#include "ck_cross.h"
#include "opl/dbopl.h"

#define PC_PIT_RATE       1193182u
#define WUP_SYNTH_RATE    24000u    /* 24 kHz internal -> exact 2x upsample to 48 kHz */
#define WUP_SLICE_SRC     240       /* 10 ms @ 24 kHz */
#define WUP_SLICE_OUT     480       /* 10 ms @ 48 kHz */

extern void SDL_t0Service(void);

static Chip opl_chip;
static volatile int sd_running = 0;
static int sd_thr = -1;
static int sd_sem = -1;
static int sd_hw_open = 0;

/* PC Speaker state */
static bool pc_spk_on = false;
static int16_t pc_cur_sample = 0;
static uint32_t pc_half_cnt = 0;
static uint32_t pc_half_bound = 1;

/* Exact PIT sample counter (same algorithm as id_sd_sdl.c) */
static uint64_t pit_scaled_num = 0;
static uint32_t pit_part_idx = 0;
static uint32_t pit_sample_off = 0;
static uint32_t pit_samples_in_part = 171; /* default ~140 Hz @ 24 kHz */

static void sd_lock_int(void)   { if (sd_sem > 0) wup_sem_wait(sd_sem, -1); }
static void sd_unlock_int(void) { if (sd_sem > 0) wup_sem_signal(sd_sem); }

static void SD_WUP_SetTimer0(int16_t int_8_divisor) {
    uint32_t div = (uint32_t)(uint16_t)int_8_divisor;
    if (div == 0) div = 65536u;
    pit_scaled_num = (uint64_t)div * (uint64_t)WUP_SYNTH_RATE;
    uint32_t sip = (uint32_t)(pit_scaled_num / PC_PIT_RATE);
    if (sip < 1) sip = 1;
    pit_samples_in_part = sip;
    pit_part_idx = 0;
    pit_sample_off = 0;
}

static void SD_WUP_alOut(uint8_t reg, uint8_t val) {
    Chip__WriteReg(&opl_chip, reg, val);
}

static void SD_WUP_PCSpkOn(bool on, int freq) {
    pc_spk_on = on;
    pc_cur_sample = 0;
    pc_half_cnt = 0;
    uint32_t b = (uint32_t)WUP_SYNTH_RATE * (uint32_t)(freq > 0 ? freq : 1);
    pc_half_bound = b ? b : 1u;
}

static void synth_opl_mono(int16_t *dst, int count) {
    static Bit32s tmp[WUP_SLICE_SRC];
    int done = 0;
    while (done < count) {
        int n = count - done;
        if (n > WUP_SLICE_SRC) n = WUP_SLICE_SRC;
        Chip__GenerateBlock2(&opl_chip, (Bitu)n, tmp);
        for (int i = 0; i < n; i++) {
            Bit32s s = tmp[i] * 2;
            if (s > 24575) s = 24575;
            else if (s < -24576) s = -24576;
            dst[done + i] = (int16_t)s;
        }
        done += n;
    }
}

static void mix_pc_speaker(int16_t *buf, int count) {
    for (int i = 0; i < count; i++) {
        int32_t m = ((int32_t)buf[i] + (int32_t)pc_cur_sample) >> 1;
        buf[i] = (int16_t)m;
        pc_half_cnt += 2u * PC_PIT_RATE;
        if (pc_half_cnt >= pc_half_bound) {
            pc_half_cnt %= pc_half_bound;
            pc_cur_sample = (int16_t)(16383 - pc_cur_sample);
        }
    }
}

static void render_slice_mono(int16_t *mono, int nsamples, int do_synth) {
    int pos = 0;
    while (pos < nsamples) {
        if (pit_sample_off == 0) {
            SDL_t0Service();
        }
        uint32_t rem_part = (pit_samples_in_part > pit_sample_off)
                          ? (pit_samples_in_part - pit_sample_off) : 1u;
        int n = nsamples - pos;
        if ((uint32_t)n > rem_part) n = (int)rem_part;

        if (do_synth) {
            synth_opl_mono(mono + pos, n);
            if (pc_spk_on) {
                mix_pc_speaker(mono + pos, n);
            }
        }
        pos += n;
        pit_sample_off += (uint32_t)n;
        if (pit_sample_off >= pit_samples_in_part) {
            pit_sample_off = 0;
            if (++pit_part_idx == PC_PIT_RATE) pit_part_idx = 0;
            uint32_t sip = (uint32_t)(((uint64_t)(pit_part_idx + 1u) * pit_scaled_num) / PC_PIT_RATE
                                    - ((uint64_t)pit_part_idx * pit_scaled_num) / PC_PIT_RATE);
            if (sip < 1) sip = 1;
            pit_samples_in_part = sip;
        }
    }
}

static void sd_audio_thread(void *arg) {
    (void)arg;
    static int16_t mono[WUP_SLICE_SRC];
    static int16_t out_lr[WUP_SLICE_OUT * 2];
    int16_t prev_s = 0;
    uint32_t next_us = wup_us();

    while (sd_running) {
        if (sd_hw_open) {
            if (wup_audio_queued() > 1440 || wup_audio_room() < WUP_SLICE_OUT) {
                wup_thread_sleep(4);
                continue;
            }
            sd_lock_int();
            render_slice_mono(mono, WUP_SLICE_SRC, 1);
            sd_unlock_int();

            /* 2x linear upsample 24 kHz mono -> 48 kHz stereo */
            for (int i = 0; i < WUP_SLICE_SRC; i++) {
                int16_t cur = mono[i];
                int16_t mid = (int16_t)(((int32_t)prev_s + (int32_t)cur) >> 1);
                out_lr[4 * i + 0] = mid;
                out_lr[4 * i + 1] = mid;
                out_lr[4 * i + 2] = cur;
                out_lr[4 * i + 3] = cur;
                prev_s = cur;
            }
            wup_audio_queue(out_lr, WUP_SLICE_OUT);
        } else {
            /* Muted / no audio device: still pace PIT accurately at 10 ms slices */
            uint32_t now = wup_us();
            if ((int32_t)(now - next_us) < 0) {
                wup_thread_sleep(4);
                continue;
            }
            next_us += 10000u;
            if ((int32_t)(now - next_us) > 50000) next_us = now;

            sd_lock_int();
            render_slice_mono(mono, WUP_SLICE_SRC, 0);
            sd_unlock_int();
        }
    }
}

static void SD_WUP_Startup(void) {
    DBOPL_InitTables();
    Chip__Chip(&opl_chip);
    Chip__Setup(&opl_chip, WUP_SYNTH_RATE);

    SD_WUP_SetTimer0(8514); /* 140 Hz default */

    sd_sem = wup_sem_new(1, 1);
    sd_hw_open = (!wup_keen_audio_muted() && wup_audio_open() == 0) ? 1 : 0;
    sd_running = 1;
    sd_thr = wup_thread_start(sd_audio_thread, NULL, 16384, 1);
}

static void SD_WUP_Shutdown(void) {
    if (sd_running) {
        sd_running = 0;
        if (sd_thr >= 0) {
            wup_thread_join(sd_thr, 1000);
            sd_thr = -1;
        }
    }
    if (sd_hw_open) {
        wup_audio_close();
        sd_hw_open = 0;
    }
    if (sd_sem > 0) {
        wup_sem_free(sd_sem);
        sd_sem = -1;
    }
}

static void SD_WUP_Lock(void) { sd_lock_int(); }
static void SD_WUP_Unlock(void) { sd_unlock_int(); }
static void SD_WUP_WaitTick(void) { wup_sleep(2); }
static unsigned int SD_WUP_Detect(void) { return SD_CARD_PC_SPEAKER | SD_CARD_OPL2; }
static void SD_WUP_SetOPL3(bool on) { (void)on; }

SD_Backend sd_wup_backend = {
    .startup = SD_WUP_Startup,
    .shutdown = SD_WUP_Shutdown,
    .lock = SD_WUP_Lock,
    .unlock = SD_WUP_Unlock,
    .alOut = SD_WUP_alOut,
    .pcSpkOn = SD_WUP_PCSpkOn,
    .setTimer0 = SD_WUP_SetTimer0,
    .waitTick = SD_WUP_WaitTick,
    .detect = SD_WUP_Detect,
    .setOPL3 = SD_WUP_SetOPL3
};

SD_Backend *SD_Impl_GetBackend(void) {
    return &sd_wup_backend;
}
