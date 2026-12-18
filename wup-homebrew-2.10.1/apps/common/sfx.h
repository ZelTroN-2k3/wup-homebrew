/* sfx.h: lightweight 48 kHz stereo PCM sound-effect synthesizer for standalone libwup apps.
 * Uses pure integer math (zero heap, non-blocking) and respects the Homebrew Menu's mute setting. */
#pragma once
#include <stdint.h>
#include "wup.h"

static int sfx__open, sfx__muted;

static inline void sfx_init(void) {
    const wup_handoff_t *ho = wup_handoff();
    sfx__muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;
    sfx__open = 0;
}
static inline void sfx_close(void) {
    if (sfx__open) { wup_audio_close(); sfx__open = 0; }
}
static inline int sfx_ready(void) {
    if (sfx__muted) return 0;
    if (!sfx__open) {
        if (wup_audio_open()) return 0;
        sfx__open = 1;
    }
    return 1;
}

/* Queue one synthesized tone (wave: 0 = warm triangle, 1 = crisp square, 2 = noise burst).
 * Total duration capped to available ring room (~200 ms) so it never blocks the game loop. */
static inline void sfx_tone(int f0, int f1, int ms, int vol, int wave) {
    if (!sfx_ready() || ms <= 0) return;
    int total = ms * 48;
    int room = wup_audio_room();
    if (room < 120) return;
    if (total > room) total = room;

    static int16_t buf[2 * 480];
    uint32_t phase = 0, lfsr = 0xACE1u;
    int attack = total < 200 ? total / 4 : 96;
    if (attack < 1) attack = 1;

    int done = 0;
    while (done < total) {
        int n = total - done;
        if (n > 480) n = 480;
        for (int i = 0; i < n; i++) {
            int t = done + i;
            int f = f0 + (int)((int64_t)(f1 - f0) * t / total);
            if (f < 40) f = 40;
            uint32_t step = (uint32_t)(((uint64_t)(uint32_t)f << 32) / 48000u);
            phase += step;

            int s = 0;
            if (wave == 0) {
                /* Warm triangle wave (-32768..32767) */
                uint32_t p = phase >> 16;
                s = (p < 32768u) ? (int)(p * 2u) - 32768 : 32767 - (int)((p - 32768u) * 2u);
            } else if (wave == 1) {
                /* Retro 25% pulse wave */
                s = (phase < 0x40000000u) ? 26000 : -26000;
            } else {
                /* Low-pass-ish stepped LFSR noise for thuds/explosions */
                if ((i & 3) == 0) {
                    uint32_t bit = ((lfsr >> 0) ^ (lfsr >> 2) ^ (lfsr >> 3) ^ (lfsr >> 5)) & 1u;
                    lfsr = (lfsr >> 1) | (bit << 15);
                }
                s = (int)(lfsr & 0xFFFFu) - 32768;
            }

            /* Linear attack + quadratic decay envelope */
            int env = 256;
            if (t < attack) env = t * 256 / attack;
            else {
                int rem = total - t;
                int d = (int)((int64_t)rem * 256 / (total - attack));
                env = (d * d) >> 8;
            }
            int32_t out = (int32_t)((int64_t)s * vol * env >> 23);
            if (out > 30000) out = 30000;
            if (out < -30000) out = -30000;
            buf[2 * i] = buf[2 * i + 1] = (int16_t)out;
        }
        wup_audio_queue(buf, n);
        done += n;
    }
}

/* Short arpeggio (fits inside ~200 ms audio ring) */
static inline void sfx_arp(const int *freqs, int count, int note_ms, int vol, int wave) {
    for (int i = 0; i < count; i++) sfx_tone(freqs[i], freqs[i], note_ms, vol, wave);
}
