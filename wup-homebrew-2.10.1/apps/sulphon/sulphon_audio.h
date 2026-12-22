#pragma once
/* sulphon_audio.h — Pure fixed-point integer 48 kHz stereo expressive SFX & bell synth for ARM926.
 * Supports pitch glides (bird chirps, jumps, rockets, paper plane, snores), warm bells,
 * soft wind/sand noise, and deep filtered thunder — 0 float in the audio loop (<1% CPU)! */
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "wup.h"

struct SaNote {
    uint16_t freq;      /* start Hz (0 = silence) */
    uint16_t freq_end;  /* end Hz (0 = same as freq) */
    uint16_t ms;        /* step delay before next note */
    uint16_t decay_ms;  /* envelope decay duration */
    uint16_t vol;       /* 0..10000 */
    uint8_t  mode;      /* 0=bell(sine+2nd), 1=pure sine, 2=soft bright wind/sand, 3=deep thunder/boom */
};

enum SaSfx {
    SA_BOOT = 0,
    SA_NEXT,
    SA_PREV,
    SA_CLICK,
    SA_ACTION,
    SA_FIREWORK,
    SA_SAND,
    SA_ON,
    SA_OFF,
    SA_HOUR,
    /* Living Builder & World ambient SFX */
    SA_BAR_GRAB,
    SA_BAR_PLACE,
    SA_JUMP,
    SA_THROW,
    SA_CRATE,
    SA_YAY,
    SA_SPARKLE,
    SA_KITE,
    SA_PLANE,
    SA_SNORE,
    SA_STARTLE,
    SA_BIRD_IN,
    SA_BIRD_HAT,
    SA_BIRD_OUT,
    SA_ROCKET,
    SA_BOOM,
    SA_THUNDER,
    /* 6 Sulphon Alarm/Timer melodies */
    SA_TONE_CLASSIC,
    SA_TONE_RISING,
    SA_TONE_CHIME,
    SA_TONE_ARCADE,
    SA_TONE_GENTLE,
    SA_TONE_BIRDS
};

struct SaVoice {
    uint32_t phase, step;
    int32_t  step_delta;
    uint32_t env, decay_mul;
    int32_t  amp, lp, lp2;
    uint16_t attack;
    uint8_t  mode;
    uint8_t  active;
};

struct SaChan {
    const SaNote* volatile seq;
    volatile int len, idx, wait;
};

static constexpr int SA_VOICES = 10;
static int16_t sa_sin[256];
static SaVoice sa_v[SA_VOICES];
static SaChan sa_ui = {nullptr, 0, 0, 0};
static SaChan sa_amb = {nullptr, 0, 0, 0};
static volatile int sa_stop = 0;
static volatile int sa_enabled = 1;
static int sa_tid = -1;
static int sa_open = 0;
static uint32_t sa_rng = 0x5A17C0DEu;

static inline int32_t sa_noise_i15() {
    sa_rng ^= sa_rng << 13; sa_rng ^= sa_rng >> 17; sa_rng ^= sa_rng << 5;
    return (int32_t)(int16_t)(sa_rng >> 16);
}

static void sa_spawn(const SaNote& n) {
    if (!n.vol || (n.mode <= 1 && !n.freq)) return;
    int slot = 0;
    uint32_t min_e = 0xFFFFFFFFu;
    for (int i = 0; i < SA_VOICES; i++) {
        if (!sa_v[i].active) { slot = i; break; }
        if (sa_v[i].env < min_e) { min_e = sa_v[i].env; slot = i; }
    }
    SaVoice& v = sa_v[slot];
    v.phase = 0;
    v.mode = n.mode;
    uint32_t d_samp = (uint32_t)(n.decay_ms > 12 ? n.decay_ms : 35) * 48u;
    if (n.mode <= 1) {
        uint32_t s0 = (uint32_t)(((uint64_t)n.freq << 32) / 48000u);
        uint16_t fe = n.freq_end ? n.freq_end : n.freq;
        uint32_t s1 = (uint32_t)(((uint64_t)fe << 32) / 48000u);
        v.step = s0;
        v.step_delta = (fe == n.freq) ? 0 : (int32_t)(((int64_t)s1 - (int64_t)s0) / (int64_t)d_samp);
    } else {
        v.step = 0;
        v.step_delta = 0;
    }
    v.amp = (int32_t)n.vol;
    v.env = 1u << 30;
    uint32_t drop = (uint32_t)(4831838208ULL / d_samp); /* 4.5 * 2^30 / d_samp */
    if (drop < 1) drop = 1;
    if (drop > (1u << 28)) drop = (1u << 28);
    v.decay_mul = (1u << 30) - drop;
    v.lp = 0;
    v.lp2 = 0;
    v.attack = 0;
    v.active = 1;
}

static inline void sa_step_chan(SaChan& c) {
    if (!c.seq) return;
    if (c.wait <= 0) {
        if (c.idx < c.len) {
            SaNote note = c.seq[c.idx++];
            sa_spawn(note);
            c.wait = (int)note.ms * 48;
        } else {
            c.seq = nullptr;
        }
    } else {
        c.wait--;
    }
}

static void sa_thread_fn(void*) {
    static int16_t pcm[2 * 1024];
    int tail_zeros = 0;
    while (!sa_stop) {
        int any = (sa_ui.seq != nullptr || sa_amb.seq != nullptr);
        if (!any) {
            for (int i = 0; i < SA_VOICES; i++) if (sa_v[i].active) { any = 1; break; }
        }
        if (!any && tail_zeros <= 0) {
            wup_thread_sleep(10);
            continue;
        }
        int room = wup_audio_room();
        if (room < 256) { wup_thread_sleep(4); continue; }
        int n = room > 1024 ? 1024 : room;

        if (!any) {
            int z = n > tail_zeros ? tail_zeros : n;
            memset(pcm, 0, (size_t)z * 2 * sizeof(int16_t));
            wup_audio_queue(pcm, z);
            tail_zeros -= z;
            continue;
        }
        tail_zeros = 512;

        for (int i = 0; i < n; i++) {
            sa_step_chan(sa_ui);
            sa_step_chan(sa_amb);
            int32_t mix = 0;
            for (int k = 0; k < SA_VOICES; k++) {
                SaVoice& v = sa_v[k];
                if (!v.active) continue;
                int32_t s;
                if (v.mode == 2) {
                    /* Soft airy filtered noise (kite breeze, sand, sparkle) */
                    v.lp += (sa_noise_i15() - v.lp) >> 2;
                    s = v.lp >> 1;
                } else if (v.mode == 3) {
                    /* Deep 2-pole low-pass noise (thunder rumble, firework boom) */
                    v.lp  += (sa_noise_i15() - v.lp) >> 5;
                    v.lp2 += (v.lp - v.lp2) >> 4;
                    s = v.lp2 * 2;
                } else {
                    uint32_t p = v.phase;
                    uint32_t idx = p >> 24;
                    int32_t frac = (int32_t)((p >> 16) & 255u);
                    int32_t s0 = sa_sin[idx];
                    int32_t s1 = sa_sin[(idx + 1) & 255u];
                    int32_t fund = s0 + (((s1 - s0) * frac) >> 8);
                    s = (v.mode == 0) ? (fund + (sa_sin[(idx << 1) & 255u] >> 2)) : fund;
                    v.phase = p + v.step;
                    v.step = (uint32_t)((int32_t)v.step + v.step_delta);
                }
                int32_t env15 = (int32_t)(v.env >> 15);
                if (v.attack < 128) {
                    env15 = (env15 * (int32_t)v.attack) >> 7;
                    v.attack++;
                }
                int32_t sv = (s * env15) >> 15;
                mix += (sv * v.amp) >> 15;
                v.env = (uint32_t)(((uint64_t)v.env * v.decay_mul) >> 30);
                if (v.env < (1u << 21)) v.active = 0;
            }
            if (mix > 28000) mix = 28000;
            else if (mix < -28000) mix = -28000;
            int16_t out = (int16_t)mix;
            pcm[2 * i] = out;
            pcm[2 * i + 1] = out;
        }
        wup_audio_queue(pcm, n);
    }
}

static void sa_init() {
    if (sa_open) return;
    for (int i = 0; i < 256; i++) {
        sa_sin[i] = (int16_t)roundf(sinf(i * 6.2831853f / 256.f) * 26000.f);
    }
    if (wup_audio_open() == 0) {
        sa_open = 1;
        sa_stop = 0;
        sa_tid = wup_thread_start(sa_thread_fn, nullptr, 8192, 2);
    }
}

static void sa_shutdown() {
    sa_stop = 1;
    sa_ui.seq = nullptr;
    sa_amb.seq = nullptr;
    if (sa_tid >= 0) {
        if (wup_thread_join(sa_tid, 250)) wup_thread_kill(sa_tid);
        sa_tid = -1;
    }
    if (sa_open) {
        wup_audio_close();
        sa_open = 0;
    }
}

static void sa_start_chan(SaChan& c, const SaNote* s, int len) {
    c.seq = nullptr;
    c.idx = 0;
    c.wait = 0;
    c.len = len;
    c.seq = s;
}

static void sa_play(SaSfx kind) {
    if (!sa_enabled || !sa_open) return;
    /* UI & Clock chimes */
    static const SaNote N_BOOT[]      = {{784,0,85,420,4200,0}, {1047,0,85,460,4400,0}, {1319,0,90,520,4600,0}, {1568,0,180,680,4800,0}};
    static const SaNote N_NEXT[]      = {{659,0,32,130,3200,0}, {988,0,60,190,3400,0}};
    static const SaNote N_PREV[]      = {{988,0,32,130,3200,0}, {659,0,60,190,3400,0}};
    static const SaNote N_CLICK[]     = {{1175,0,25,75,2800,0}};
    static const SaNote N_ACTION[]    = {{1047,0,55,220,3600,0}, {1568,0,120,320,3800,0}};
    static const SaNote N_FIREWORK[]  = {{420,1250,140,180,2600,1}, {0,0,70,20,0,0}, {1,0,40,260,5400,3}, {1865,0,45,260,3400,0}, {2349,0,60,300,3200,0}, {1,0,90,220,3000,2}};
    static const SaNote N_SAND[]      = {{1,0,120,320,2600,2}, {880,660,70,180,1800,1}};
    static const SaNote N_ON[]        = {{880,0,45,160,3400,0}, {1319,0,90,260,3600,0}};
    static const SaNote N_OFF[]       = {{1319,0,45,160,3400,0}, {880,0,90,260,3400,0}};
    static const SaNote N_HOUR[]      = {{1319,0,240,750,4800,0}, {1047,0,360,1100,5000,0}};

    /* Living Builder & World micro-SFX (gentle, charming, never harsh) */
    static const SaNote N_BAR_GRAB[]  = {{390,540,40,65,2400,1}};
    static const SaNote N_BAR_PLACE[] = {{660,0,28,90,2400,0}, {990,0,55,140,2600,0}};
    static const SaNote N_JUMP[]      = {{290,560,60,85,2000,1}};
    static const SaNote N_THROW[]     = {{580,270,70,95,2100,1}};
    static const SaNote N_CRATE[]     = {{230,130,45,75,3000,1}, {1,0,30,45,1600,3}};
    static const SaNote N_YAY[]       = {{880,0,45,160,2800,0}, {1175,0,45,180,3000,0}, {1568,0,110,280,3200,0}};
    static const SaNote N_SPARKLE[]   = {{2093,0,35,90,1500,1}, {2637,0,55,130,1400,1}};
    static const SaNote N_KITE[]      = {{1,0,140,340,2200,2}, {698,1047,120,240,2000,1}};
    static const SaNote N_PLANE[]     = {{960,590,140,220,2200,1}, {590,780,100,180,1700,1}};
    static const SaNote N_SNORE[]     = {{185,138,240,340,1400,1}};
    static const SaNote N_STARTLE[]   = {{440,920,65,110,2800,1}, {1175,0,50,120,2400,0}};
    static const SaNote N_BIRD_IN[]   = {{2750,3450,55,70,2000,1}, {0,0,30,10,0,0}, {3050,3750,70,90,2100,1}};
    static const SaNote N_BIRD_HAT[]  = {{2900,3600,50,65,2200,1}, {3300,4000,55,80,2300,1}, {2600,3200,60,90,1900,1}};
    static const SaNote N_BIRD_OUT[]  = {{1,0,45,85,1500,2}, {3300,2350,70,95,1800,1}};
    static const SaNote N_ROCKET[]    = {{420,1320,160,220,2500,1}, {1,0,120,180,1800,2}};
    static const SaNote N_BOOM[]      = {{1,0,35,340,5600,3}, {1,0,70,260,2600,2}, {2217,0,55,240,2600,0}, {2794,0,80,280,2400,0}};
    static const SaNote N_THUNDER[]   = {{1,0,90,620,5200,3}, {95,62,220,540,2600,1}};

    /* 6 Sulphon ringtones */
    static const SaNote N_T_CLASSIC[] = {{2093,0,110,120,4400,0}, {0,0,70,10,0,0}, {2093,0,110,120,4400,0}, {0,0,70,10,0,0}, {2093,0,110,120,4400,0}, {0,0,70,10,0,0}, {2093,0,160,180,4400,0}};
    static const SaNote N_T_RISING[]  = {{523,0,110,240,3800,0}, {659,0,110,260,4000,0}, {784,0,110,280,4200,0}, {1047,0,110,320,4400,0}, {1319,0,260,520,4600,0}};
    static const SaNote N_T_CHIME[]   = {{1319,0,180,480,4400,0}, {988,0,180,520,4400,0}, {784,0,360,720,4600,0}};
    static const SaNote N_T_ARCADE[]  = {{880,0,75,110,3800,0}, {1760,0,75,110,4000,0}, {880,0,75,110,3800,0}, {1760,0,75,110,4000,0}, {1320,0,180,320,4400,0}};
    static const SaNote N_T_GENTLE[]  = {{659,0,280,680,3600,1}, {784,0,280,720,3800,1}, {988,0,520,1000,4000,1}};
    static const SaNote N_T_BIRDS[]   = {{2600,3400,70,90,3400,1}, {0,0,55,10,0,0}, {2900,3700,80,100,3600,1}, {0,0,160,10,0,0}, {2700,3500,75,95,3400,1}, {3100,3850,90,120,3600,1}};

    /* Route UI/chimes to sa_ui and ambient world effects to sa_amb so they never clip each other! */
    switch (kind) {
        case SA_BOOT:      sa_start_chan(sa_ui, N_BOOT, 4); break;
        case SA_NEXT:      sa_start_chan(sa_ui, N_NEXT, 2); break;
        case SA_PREV:      sa_start_chan(sa_ui, N_PREV, 2); break;
        case SA_CLICK:     sa_start_chan(sa_ui, N_CLICK, 1); break;
        case SA_ACTION:    sa_start_chan(sa_ui, N_ACTION, 2); break;
        case SA_FIREWORK:  sa_start_chan(sa_ui, N_FIREWORK, 6); break;
        case SA_SAND:      sa_start_chan(sa_amb, N_SAND, 2); break;
        case SA_ON:        sa_start_chan(sa_ui, N_ON, 2); break;
        case SA_OFF:       sa_start_chan(sa_ui, N_OFF, 2); break;
        case SA_HOUR:      sa_start_chan(sa_ui, N_HOUR, 2); break;

        case SA_BAR_GRAB:  sa_start_chan(sa_amb, N_BAR_GRAB, 1); break;
        case SA_BAR_PLACE: sa_start_chan(sa_amb, N_BAR_PLACE, 2); break;
        case SA_JUMP:      sa_start_chan(sa_amb, N_JUMP, 1); break;
        case SA_THROW:     sa_start_chan(sa_amb, N_THROW, 1); break;
        case SA_CRATE:     sa_start_chan(sa_amb, N_CRATE, 2); break;
        case SA_YAY:       sa_start_chan(sa_amb, N_YAY, 3); break;
        case SA_SPARKLE:   sa_start_chan(sa_amb, N_SPARKLE, 2); break;
        case SA_KITE:      sa_start_chan(sa_amb, N_KITE, 2); break;
        case SA_PLANE:     sa_start_chan(sa_amb, N_PLANE, 2); break;
        case SA_SNORE:     sa_start_chan(sa_amb, N_SNORE, 1); break;
        case SA_STARTLE:   sa_start_chan(sa_amb, N_STARTLE, 2); break;
        case SA_BIRD_IN:   sa_start_chan(sa_amb, N_BIRD_IN, 3); break;
        case SA_BIRD_HAT:  sa_start_chan(sa_amb, N_BIRD_HAT, 3); break;
        case SA_BIRD_OUT:  sa_start_chan(sa_amb, N_BIRD_OUT, 2); break;
        case SA_ROCKET:    sa_start_chan(sa_amb, N_ROCKET, 2); break;
        case SA_BOOM:      sa_start_chan(sa_amb, N_BOOM, 4); break;
        case SA_THUNDER:   sa_start_chan(sa_amb, N_THUNDER, 2); break;

        case SA_TONE_CLASSIC: sa_start_chan(sa_ui, N_T_CLASSIC, 7); break;
        case SA_TONE_RISING:  sa_start_chan(sa_ui, N_T_RISING, 5); break;
        case SA_TONE_CHIME:   sa_start_chan(sa_ui, N_T_CHIME, 3); break;
        case SA_TONE_ARCADE:  sa_start_chan(sa_ui, N_T_ARCADE, 5); break;
        case SA_TONE_GENTLE:  sa_start_chan(sa_ui, N_T_GENTLE, 3); break;
        case SA_TONE_BIRDS:   sa_start_chan(sa_ui, N_T_BIRDS, 6); break;
    }
}
static inline void sa_play_force(SaSfx kind) {
    int prev = sa_enabled; sa_enabled = 1; sa_play(kind); sa_enabled = prev;
}
