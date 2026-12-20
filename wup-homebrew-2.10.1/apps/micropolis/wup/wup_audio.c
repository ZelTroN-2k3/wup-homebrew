/* wup_audio.c: Native 48 kHz stereo 6-voice SFX mixer, ambient city-builder synth soundtrack,
 * procedural thunder/chime FX & rumble controller for Micropolis v2.0 Pro on Wii U GamePad. */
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
static volatile int music_enabled = 1;
static volatile int music_mood = 0; /* 0 = day, 1 = dusk, 2 = night */

/* ---- 256-entry signed 12-bit sine wavetable (-2048..2047) ---- */
static int16_t sin_tab[256];

static void init_sin_tab(void) {
    /* Bhaskara/parabolic quarter-wave approximation in pure integer math -> smooth musical sine */
    for (int i = 0; i < 256; i++) {
        int q = i & 127;
        int x = (q <= 64) ? q : (128 - q); /* 0..64 */
        /* sin(pi*x/128) ~= 4*x*(128-x) / (4096 + ...), high-accuracy polynomial */
        int32_t num = 4 * x * (128 - x);          /* 0..16384 */
        int32_t den = 20480 - (num >> 2);         /* 20480..16384 */
        int32_t s = (num * 2047) / den;
        if (s > 2047) s = 2047;
        sin_tab[i] = (int16_t)((i < 128) ? s : -s);
    }
}

static inline int32_t osc_sin(uint32_t ph) {
    return sin_tab[(ph >> 24) & 255u];
}

/* ---- Ambient City-Builder Polyphonic Synth (4 voices: Bass + 2 Chord Pad + Rhodes Melody) ---- */
typedef struct {
    uint32_t ph;
    uint32_t inc;
    int32_t  env;     /* 0..32768 */
    int32_t  decay;   /* per-sample decay step */
    int32_t  pan_l;   /* 0..256 */
    int32_t  pan_r;   /* 0..256 */
    int      bright;  /* 0=warm sine, 1=electric piano bell */
} synth_v_t;

static synth_v_t sv[4];
static uint32_t  seq_samp = 0;
static int       seq_step = 0;

/* MIDI note -> 32-bit phase increment at 48 kHz (notes 36..84: C2..C6) */
static const uint32_t MIDI_INC[49] = {
    /* C2..B2 (36..47) */
    5851163u,  6199084u,  6567693u,  6958220u,  7371968u,  7810319u,
    8274734u,  8766765u,  9288053u,  9840337u, 10425461u, 11045378u,
    /* C3..B3 (48..59) */
    11702326u, 12398168u, 13135386u, 13916440u, 14743936u, 15620638u,
    16549468u, 17533530u, 18576106u, 19680674u, 20850922u, 22090756u,
    /* C4..B4 (60..71) */
    23404652u, 24796336u, 26270772u, 27832880u, 29487872u, 31241276u,
    33098936u, 35067060u, 37152212u, 39361348u, 41701844u, 44181512u,
    /* C5..C6 (72..84) */
    46809304u, 49592672u, 52541544u, 55665760u, 58975744u, 62482552u,
    66197872u, 70134120u, 74304424u, 78722696u, 83403688u, 88363024u,
    93618608u
};

static uint32_t midi_to_inc(int note) {
    if (note < 36) note = 36;
    if (note > 84) note = 84;
    return MIDI_INC[note - 36];
}

/* 32-step relaxing SimCity-inspired progressions (0 = rest) */
/* Mood 0 (Day): Bright Cmaj7 -> Am7 -> Fmaj7 -> G6 */
static const uint8_t DAY_BASS[16] = { 48,0,0,0, 45,0,0,0, 41,0,0,0, 43,0,0,0 };
static const uint8_t DAY_CHD1[16] = { 64,0,0,0, 60,0,0,0, 60,0,0,0, 62,0,0,0 };
static const uint8_t DAY_CHD2[16] = { 71,0,0,0, 67,0,0,0, 64,0,0,0, 67,0,0,0 };
static const uint8_t DAY_MEL[32]  = {
    72, 0, 76, 79,  76, 0, 74, 0,  72, 0, 69, 72,  76, 0, 74, 0,
    72, 0, 76, 81,  79, 0, 76, 0,  74, 76, 79, 0,  74, 0, 71, 0
};

/* Mood 1 (Dusk): Warm Fmaj9 -> Em7 -> Dm9 -> Cmaj7 */
static const uint8_t DUSK_BASS[16] = { 41,0,0,0, 40,0,0,0, 38,0,0,0, 48,0,0,0 };
static const uint8_t DUSK_CHD1[16] = { 60,0,0,0, 59,0,0,0, 57,0,0,0, 60,0,0,0 };
static const uint8_t DUSK_CHD2[16] = { 67,0,0,0, 67,0,0,0, 64,0,0,0, 64,0,0,0 };
static const uint8_t DUSK_MEL[32]  = {
    69, 0, 72, 0,  76, 0, 72, 0,  71, 0, 74, 0,  76, 0, 0, 0,
    69, 0, 72, 74, 72, 0, 69, 0,  67, 0, 71, 0,  72, 0, 0, 0
};

/* Mood 2 (Night): Deep atmospheric Am9 -> Fmaj7 -> Dm7 -> E7sus4 */
static const uint8_t NIGHT_BASS[16] = { 45,0,0,0, 41,0,0,0, 38,0,0,0, 40,0,0,0 };
static const uint8_t NIGHT_CHD1[16] = { 60,0,0,0, 60,0,0,0, 57,0,0,0, 59,0,0,0 };
static const uint8_t NIGHT_CHD2[16] = { 67,0,0,0, 64,0,0,0, 64,0,0,0, 64,0,0,0 };
static const uint8_t NIGHT_MEL[32]  = {
    72, 0, 0, 76,  0, 0, 71, 0,  69, 0, 0, 72,  0, 0, 67, 0,
    65, 0, 0, 69,  0, 0, 72, 0,  71, 0, 67, 0,  64, 0, 0, 0
};

/* Procedural FX state: thunder rumble + modern UI chimes */
static volatile int thunder_rem = 0;
static uint32_t     thunder_rng = 0x13579BDFu;
static int32_t      thunder_lp  = 0;

static volatile int chime_rem   = 0;
static uint32_t     chime_ph1   = 0, chime_inc1 = 0;
static uint32_t     chime_ph2   = 0, chime_inc2 = 0;
static int          chime_len   = 1;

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

void mp_audio_set_music(int on) { music_enabled = on ? 1 : 0; }
int  mp_audio_get_music(void)   { return music_enabled; }
void mp_audio_set_mood(int m)   { if (m >= 0 && m <= 2) music_mood = m; }

void mp_audio_play_thunder(void) {
    if (audio_muted) return;
    thunder_rem = 48000; /* 1.0 s rolling low rumble */
    mp_rumble_pulse(90);
}

void mp_audio_play_chime(int positive) {
    if (audio_muted) return;
    chime_ph1 = 0; chime_ph2 = 0;
    if (positive) {
        chime_inc1 = midi_to_inc(72); /* C5 */
        chime_inc2 = midi_to_inc(79); /* G5 */
    } else {
        chime_inc1 = midi_to_inc(67); /* G4 */
        chime_inc2 = midi_to_inc(63); /* Eb4 */
    }
    chime_len = 9600; /* 200 ms */
    chime_rem = chime_len;
}

static void synth_trigger_step(void) {
    int mood = music_mood;
    const uint8_t *bs = (mood == 0) ? DAY_BASS : (mood == 1) ? DUSK_BASS : NIGHT_BASS;
    const uint8_t *c1 = (mood == 0) ? DAY_CHD1 : (mood == 1) ? DUSK_CHD1 : NIGHT_CHD1;
    const uint8_t *c2 = (mood == 0) ? DAY_CHD2 : (mood == 1) ? DUSK_CHD2 : NIGHT_CHD2;
    const uint8_t *ml = (mood == 0) ? DAY_MEL  : (mood == 1) ? DUSK_MEL  : NIGHT_MEL;

    int s16 = (seq_step >> 1) & 15;
    int s32 = seq_step & 31;

    if ((seq_step & 1) == 0) {
        if (bs[s16]) {
            sv[0].inc = midi_to_inc(bs[s16]);
            sv[0].env = 22000;
            sv[0].decay = 1;
            sv[0].pan_l = 160; sv[0].pan_r = 160; sv[0].bright = 0;
        }
        if (c1[s16]) {
            sv[1].inc = midi_to_inc(c1[s16]);
            sv[1].env = 14000;
            sv[1].decay = 1;
            sv[1].pan_l = 190; sv[1].pan_r = 110; sv[1].bright = 0;
        }
        if (c2[s16]) {
            sv[2].inc = midi_to_inc(c2[s16]);
            sv[2].env = 13000;
            sv[2].decay = 1;
            sv[2].pan_l = 110; sv[2].pan_r = 190; sv[2].bright = 0;
        }
    }
    if (ml[s32]) {
        sv[3].inc = midi_to_inc(ml[s32]);
        sv[3].env = (mood == 2) ? 14000 : 18000;
        sv[3].decay = (mood == 2) ? 1 : 2;
        sv[3].pan_l = 140; sv[3].pan_r = 180; sv[3].bright = 1;
    }
    seq_step = (seq_step + 1) & 31;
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

        int any_sfx = (thunder_rem > 0 || chime_rem > 0);
        if (!any_sfx) {
            for (int v = 0; v < MP_MIX_VOICES; v++) {
                if (voices[v].active) { any_sfx = 1; break; }
            }
        }
        int mus_on = music_enabled;
        if (!any_sfx && !mus_on) {
            memset(out48, 0, sizeof out48);
            wup_audio_queue(out48, MP_SLICE_OUT);
            wup_thread_sleep(8);
            continue;
        }

        uint32_t step_len = (music_mood == 2) ? 26000u : (music_mood == 1) ? 21000u : 17500u;

        if (audio_sem > 0) wup_sem_wait(audio_sem, -1);
        for (int i = 0; i < MP_SLICE_OUT; i++) {
            int32_t accL = 0, accR = 0;

            /* 1. Ambient Synth Soundtrack (subtle background bed) */
            if (mus_on) {
                if (seq_samp == 0) synth_trigger_step();
                if (++seq_samp >= step_len) seq_samp = 0;
                for (int v = 0; v < 4; v++) {
                    if (sv[v].env <= 8) continue;
                    sv[v].ph += sv[v].inc;
                    int32_t w = osc_sin(sv[v].ph);
                    if (sv[v].bright) {
                        /* Warm electric-piano 2nd harmonic */
                        w = (w * 3 + osc_sin(sv[v].ph << 1)) >> 2;
                    }
                    int32_t s = (w * (sv[v].env >> 7)) >> 9; /* soft ambient level */
                    accL += (s * sv[v].pan_l) >> 8;
                    accR += (s * sv[v].pan_r) >> 8;
                    sv[v].env -= sv[v].decay;
                }
            }

            /* 2. Authentic 6-Voice WAV SFX */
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
                int32_t out = (smp * vc->gain) >> 8;
                accL += out;
                accR += out;
                vc->phase += vc->step;
            }

            /* 3. Procedural Distant Thunder */
            if (thunder_rem > 0) {
                thunder_rng = thunder_rng * 1664525u + 1013904223u;
                int32_t n = (int32_t)((int16_t)(thunder_rng >> 16));
                thunder_lp += (n - thunder_lp) >> 6; /* deep low-pass rumble */
                int32_t env = (thunder_rem > 36000) ? (48000 - thunder_rem) : (thunder_rem >> 2);
                int32_t ts = (thunder_lp * (env >> 6)) >> 7;
                accL += ts;
                accR += ts;
                thunder_rem--;
            }

            /* 4. Modern Two-Tone UI Chime */
            if (chime_rem > 0) {
                int half = chime_len >> 1;
                int32_t env = (chime_rem * 255) / chime_len;
                int32_t cs;
                if (chime_rem > half) {
                    chime_ph1 += chime_inc1;
                    cs = osc_sin(chime_ph1);
                } else {
                    chime_ph2 += chime_inc2;
                    cs = osc_sin(chime_ph2);
                }
                int32_t co = (cs * env) >> 7;
                accL += co;
                accR += co;
                chime_rem--;
            }

            if (accL > 30000) accL = 30000; else if (accL < -30000) accL = -30000;
            if (accR > 30000) accR = 30000; else if (accR < -30000) accR = -30000;
            out48[2 * i]     = (int16_t)accL;
            out48[2 * i + 1] = (int16_t)accR;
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
    init_sin_tab();
    memset(voices, 0, sizeof voices);
    memset(sv, 0, sizeof sv);
    seq_samp = 0;
    seq_step = 0;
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
