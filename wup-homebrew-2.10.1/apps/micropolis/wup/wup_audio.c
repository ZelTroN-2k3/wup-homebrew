/* wup_audio.c: Native 48 kHz 6-voice SFX mixer & rumble controller for Micropolis on Wii U GamePad. */
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "wup.h"
#include "micropolis_assets.h"
#include "wup_micropolis.h"

#define MP_MIX_VOICES 6
#define MP_SLICE_OUT  480  /* 10 ms at 48 kHz */

typedef struct {
    volatile int active;
    const int8_t *samples;
    uint32_t length;
    uint32_t phase;  /* 16.16 fixed point */
    uint32_t step;
    int      gain;   /* 0..256 */
} mp_voice_t;

static int8_t *sfx_pcm = NULL;
static mp_voice_t voices[MP_MIX_VOICES];
static volatile int audio_running = 0;
static int audio_hw_open = 0;
static int audio_thr = -1;
static int audio_sem = -1;
static int audio_muted = 0;

static uint32_t rumble_until_ms = 0;
static int rumble_on = 0;

static uint32_t now_ms(void) { return wup_us() / 1000u; }

void mp_rumble_pulse(int ms) {
    if (ms <= 0) return;
    uint32_t until = now_ms() + (uint32_t)ms;
    if ((int32_t)(until - rumble_until_ms) > 0) rumble_until_ms = until;
    if (!rumble_on) {
        rumble_on = 1;
        wup_rumble(1);
    }
}

void mp_rumble_tick(void) {
    if (rumble_on && (int32_t)(now_ms() - rumble_until_ms) >= 0) {
        rumble_on = 0;
        rumble_until_ms = 0;
        wup_rumble(0);
    }
}

static void audio_thread_fn(void *arg) {
    (void)arg;
    static int16_t out48[MP_SLICE_OUT * 2];
    int burst = 0;

    while (audio_running) {
        if (!audio_hw_open || audio_muted) {
            wup_thread_sleep(12);
            continue;
        }
        if (wup_audio_queued() > 2400 || wup_audio_room() < MP_SLICE_OUT) {
            burst = 0;
            wup_thread_sleep(4);
            continue;
        }

        int any = 0;
        for (int v = 0; v < MP_MIX_VOICES; v++) {
            if (voices[v].active) { any = 1; break; }
        }
        if (!any) {
            memset(out48, 0, sizeof out48);
            wup_audio_queue(out48, MP_SLICE_OUT);
            wup_thread_sleep(8);
            continue;
        }

        if (audio_sem > 0) wup_sem_wait(audio_sem, -1);
        for (int i = 0; i < MP_SLICE_OUT; i++) {
            int32_t acc = 0;
            for (int v = 0; v < MP_MIX_VOICES; v++) {
                mp_voice_t *vc = &voices[v];
                if (!vc->active || !vc->samples) continue;
                uint32_t idx = vc->phase >> 16;
                if (idx >= vc->length) {
                    vc->active = 0;
                    continue;
                }
                int32_t s0 = (int32_t)vc->samples[idx] << 8;
                int32_t s1 = (idx + 1 < vc->length) ? ((int32_t)vc->samples[idx + 1] << 8) : s0;
                int32_t frac = (int32_t)(vc->phase & 0xFFFFu);
                int32_t smp = s0 + (((s1 - s0) * frac) >> 16);
                acc += (smp * vc->gain) >> 8;
                vc->phase += vc->step;
            }
            if (acc > 30000) acc = 30000;
            else if (acc < -30000) acc = -30000;
            out48[2 * i]     = (int16_t)acc;
            out48[2 * i + 1] = (int16_t)acc;
        }
        if (audio_sem > 0) wup_sem_signal(audio_sem);

        wup_audio_queue(out48, MP_SLICE_OUT);
        if (++burst >= 2) {
            burst = 0;
            wup_thread_sleep(2);
        }
    }
}

void mp_audio_init(int muted) {
    audio_muted = muted;
    memset(voices, 0, sizeof voices);
    if (!sfx_pcm && mp_sfx_raw_len > 0) {
        sfx_pcm = (int8_t *)malloc(mp_sfx_raw_len);
        if (sfx_pcm) {
            unsigned out_len = mp_sfx_raw_len;
            if (wup_inflate(sfx_pcm, &out_len, mp_sfx_blob, mp_sfx_comp_len) != 0) {
                free(sfx_pcm);
                sfx_pcm = NULL;
            }
        }
    }
    audio_sem = wup_sem_new(1, 1);
    audio_hw_open = (!muted && wup_audio_open() == 0) ? 1 : 0;
    audio_running = 1;
    audio_thr = wup_thread_start(audio_thread_fn, NULL, 8192, 1);
}

void mp_audio_shutdown(void) {
    if (rumble_on) { wup_rumble(0); rumble_on = 0; }
    if (audio_running) {
        audio_running = 0;
        if (audio_thr >= 0) { wup_thread_join(audio_thr, 1000); audio_thr = -1; }
    }
    if (audio_hw_open) { wup_audio_close(); audio_hw_open = 0; }
    if (audio_sem > 0) { wup_sem_free(audio_sem); audio_sem = -1; }
    if (sfx_pcm) { free(sfx_pcm); sfx_pcm = NULL; }
}

static int find_sfx(const char *key) {
    if (!key) return -1;
    for (int i = 0; i < MP_NUM_SFX; i++) {
        const char *a = mp_sfx_table[i].name;
        const char *b = key;
        int eq = 1;
        while (*a && *b) {
            if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) { eq = 0; break; }
            a++; b++;
        }
        if (eq && !*a && !*b) return i;
    }
    return -1;
}

void mp_audio_play(const char *name) {
    if (!name || !sfx_pcm || audio_muted) return;
    int idx = find_sfx(name);
    if (idx < 0) return;

    uint32_t step = (uint32_t)(((uint64_t)MP_SFX_RATE << 16) / 48000u);
    if (audio_sem > 0) wup_sem_wait(audio_sem, -1);
    int slot = 0;
    for (int i = 0; i < MP_MIX_VOICES; i++) {
        if (!voices[i].active) { slot = i; break; }
    }
    voices[slot].samples = sfx_pcm + mp_sfx_table[idx].off;
    voices[slot].length  = mp_sfx_table[idx].len;
    voices[slot].phase   = 0;
    voices[slot].step    = step;
    voices[slot].gain    = 200;
    voices[slot].active  = 1;
    if (audio_sem > 0) wup_sem_signal(audio_sem);
}
