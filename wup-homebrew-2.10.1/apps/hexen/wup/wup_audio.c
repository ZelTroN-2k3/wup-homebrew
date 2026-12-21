/* wup_audio.c: Native 48 kHz stereo audio thread for DOOM on Wii U GamePad (WUP-010).
 *  - DG_sound_module : 8-channel DMX 8-bit PCM SFX mixer (zero-copy from WAD lumps,
 *                      16.16 fixed-point resampling, stereo panning, rumble triggers).
 *  - DG_music_module : Authentic DOOM .MUS + GENMIDI -> integer DBOPL (OPL2 AdLib)
 *                      synthesizer at 24 kHz -> 2x linear upsample to 48 kHz stereo. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "wup.h"
#include "wup_doom.h"
#include "dbopl.h"

#include "doomtype.h"
#include "i_sound.h"
#include "w_wad.h"
#include "z_zone.h"

#define WUP_SYNTH_RATE   16000
#define WUP_SLICE_SRC    160   /* 10 ms at 16 kHz */
#define WUP_SLICE_OUT    480   /* 10 ms at 48 kHz (exact 3x upsample) */
#define NUM_SFX_VOICES   8
#define NUM_OPL_VOICES   9
#define NUM_MUS_CHANS    16

/* ---------------- Audio Thread & Sync ---------------- */
static int audio_thr = -1;
static int audio_sem = -1;
static volatile int audio_running = 0;
static int audio_hw_open = 0;
static int audio_inited = 0;

static void audio_lock(void)   { if (audio_sem > 0) wup_sem_wait(audio_sem, -1); }
static void audio_unlock(void) { if (audio_sem > 0) wup_sem_signal(audio_sem); }

/* ---------------- DMX 8-bit SFX Mixer ---------------- */
typedef struct {
    volatile int active;
    void        *lump_ptr;
    const uint8_t *samples;
    uint32_t     length;
    uint32_t     phase;   /* 16.16 fixed point */
    uint32_t     step;    /* 16.16 fixed point */
    volatile int lvol;    /* 0..127 */
    volatile int rvol;    /* 0..127 */
} sfx_voice_t;

static sfx_voice_t sfx_voices[NUM_SFX_VOICES];
static boolean sfx_use_prefix = false;

/* Release a cached lump back to PU_CACHE if no other voice holds it (main thread only!). */
static void release_lump_if_unused(void *ptr) {
    if (!ptr) return;
    for (int i = 0; i < NUM_SFX_VOICES; i++) {
        if (sfx_voices[i].lump_ptr == ptr) return;
    }
    Z_ChangeTag(ptr, PU_CACHE);
}

static void calc_stereo_vol(int vol, int sep, int *lv, int *rv) {
    if (vol < 0) vol = 0; else if (vol > 127) vol = 127;
    if (sep < 0) sep = 0; else if (sep > 254) sep = 254;
    /* sep = 0 (full left) .. 127 (center) .. 254 (full right) */
    int l = (vol * (255 - sep)) >> 7;
    int r = (vol * (sep + 1)) >> 7;
    if (l > 127) l = 127;
    if (r > 127) r = 127;
    *lv = l;
    *rv = r;
}

static void trigger_sfx_rumble(const char *name) {
    if (!name) return;
    if (strstr(name, "fgt") || strstr(name, "axe") || strstr(name, "ham")) wup_doom_rumble(65);
    else if (strstr(name, "mace") || strstr(name, "wraith") || strstr(name, "expl")) wup_doom_rumble(95);
    else if (strstr(name, "wand") || strstr(name, "frost") || strstr(name, "lght")) wup_doom_rumble(45);
    else if (strstr(name, "pain")) wup_doom_rumble(110);
    else if (strstr(name, "dth") || strstr(name, "death")) wup_doom_rumble(180);
}

/* ---------------- Authentic DOOM GENMIDI + .MUS -> OPL2 Synth ---------------- */
#pragma pack(push, 1)
typedef struct {
    uint8_t tremolo;
    uint8_t attack;
    uint8_t sustain;
    uint8_t waveform;
    uint8_t scale;
    uint8_t level;
} genmidi_op_t;

typedef struct {
    genmidi_op_t modulator;
    uint8_t      feedback;
    genmidi_op_t carrier;
    uint8_t      unused;
    int16_t      base_note_offset;
} genmidi_voice_t;

typedef struct {
    uint16_t        flags;
    uint8_t         fine_tune;
    uint8_t         fixed_note;
    genmidi_voice_t voices[2];
} genmidi_instr_t;
#pragma pack(pop)

#define GENMIDI_NUM_INSTRS 175
#define GENMIDI_FLAG_FIXED 0x0001

static const uint8_t opl_mod_slot[9] = { 0x00, 0x01, 0x02, 0x08, 0x09, 0x0A, 0x10, 0x11, 0x12 };
static const uint8_t opl_car_slot[9] = { 0x03, 0x04, 0x05, 0x0B, 0x0C, 0x0D, 0x13, 0x14, 0x15 };

/* DMX logarithmic volume table (maps 0..127 to 0..63 OPL2 gain, inverted to attenuation) */
static const uint8_t dmx_vol_table[128] = {
    0,  1,  3,  5,  6,  8, 10, 11, 13, 14, 16, 17, 19, 20, 22, 23,
   25, 26, 27, 29, 30, 32, 33, 34, 35, 37, 38, 39, 41, 42, 43, 44,
   45, 46, 47, 48, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61,
   62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77,
   78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93,
   94, 95, 96, 97, 98, 99,100,101,102,103,104,105,106,107,108,109,
  110,111,112,113,114,115,116,117,118,119,120,121,122,123,124,125,
  126,127,127,127,127,127,127,127,127,127,127,127,127,127,127,127
};

/* OPL2 F-numbers for 12 semitones + 1 extra (for linear pitch-bend interpolation) */
/* Base octave (block=4 -> C4 = 261.63 Hz: F = f * 2^16 / 49716) */
static const uint16_t opl_fnum[13] = {
    345, 365, 387, 410, 435, 460, 488, 517, 547, 580, 615, 651, 690
};

typedef struct {
    int     in_use;
    int     mus_ch;
    int     note;       /* original MUS note */
    int     eff_note;   /* transposed/fixed note */
    int     note_vol;   /* 0..127 */
    uint32_t age;
    const genmidi_voice_t *gv;
    uint8_t reg_b0;
} opl_voice_t;

typedef struct {
    uint8_t patch;
    uint8_t volume;     /* 0..127 */
    uint8_t expression; /* 0..127 */
    uint8_t last_vol;   /* last note volume 0..127 */
    int8_t  bend;       /* -128..127 */
} mus_chan_t;

typedef struct {
    uint8_t *data;
    int      len;
    int      score_start;
    int      score_end;
} mus_song_t;

static Chip            opl_chip;
static int             opl_inited = 0;
static genmidi_instr_t genmidi[GENMIDI_NUM_INSTRS];
static int             genmidi_loaded = 0;

static opl_voice_t     opl_voices[NUM_OPL_VOICES];
static mus_chan_t      mus_chans[NUM_MUS_CHANS];
static uint32_t        opl_age_counter = 1;

static mus_song_t     *cur_song = NULL;
static int             mus_pos = 0;
static int             mus_delay = 0;
static int             mus_looping = 0;
static volatile int    mus_playing = 0;
static volatile int    mus_paused = 0;
static volatile int    mus_master_vol = 96; /* 0..127 */
static uint32_t        mus_tick_acc = 0;

static void opl_write(uint32_t reg, uint8_t val) {
    Chip__WriteReg(&opl_chip, reg, val);
}

static void opl_reset_chip(void) {
    if (!opl_inited) {
        DBOPL_InitTables();
        Chip__Chip(&opl_chip);
        Chip__Setup(&opl_chip, WUP_SYNTH_RATE);
        opl_inited = 1;
    }
    for (int r = 0x01; r <= 0xF5; r++) opl_write((uint32_t)r, 0);
    opl_write(0x01, 0x20); /* Enable OPL2 waveforms */
    opl_write(0x08, 0x00);
    opl_write(0xBD, 0x00); /* Melodic 9-voice mode */
    memset(opl_voices, 0, sizeof opl_voices);
    for (int i = 0; i < NUM_MUS_CHANS; i++) {
        mus_chans[i].patch = 0;
        mus_chans[i].volume = 127;
        mus_chans[i].expression = 127;
        mus_chans[i].last_vol = 100;
        mus_chans[i].bend = 0;
    }
    opl_age_counter = 1;
}

static void opl_set_voice_volume(int v) {
    opl_voice_t *ov = &opl_voices[v];
    if (!ov->gv) return;
    const mus_chan_t *mc = &mus_chans[ov->mus_ch];
    int vol = (ov->note_vol * mc->volume) >> 7;
    vol = (vol * mc->expression) >> 7;
    vol = (vol * mus_master_vol) >> 7;
    if (vol < 0) vol = 0; else if (vol > 127) vol = 127;
    int atten = 63 - (dmx_vol_table[vol] >> 1); /* 63 = silent, 0 = full */

    uint8_t car_tl = (uint8_t)(ov->gv->carrier.level & 0x3F);
    int c_lvl = car_tl + atten;
    if (c_lvl > 63) c_lvl = 63;
    opl_write(0x40 + opl_car_slot[v], (uint8_t)((ov->gv->carrier.scale & 0xC0) | c_lvl));

    uint8_t mod_tl = (uint8_t)(ov->gv->modulator.level & 0x3F);
    if (ov->gv->feedback & 0x01) {
        int m_lvl = mod_tl + atten;
        if (m_lvl > 63) m_lvl = 63;
        opl_write(0x40 + opl_mod_slot[v], (uint8_t)((ov->gv->modulator.scale & 0xC0) | m_lvl));
    } else {
        opl_write(0x40 + opl_mod_slot[v], (uint8_t)((ov->gv->modulator.scale & 0xC0) | mod_tl));
    }
}

static void opl_set_voice_freq(int v, int key_on) {
    opl_voice_t *ov = &opl_voices[v];
    int note = ov->eff_note;
    /* Pitch bend: ±2 semitones (±256 in 1/128-semitone units) */
    int bend = (ov->mus_ch == 15) ? 0 : (int)mus_chans[ov->mus_ch].bend;
    int fine = note * 128 + bend * 2;
    if (fine < 12 * 128) fine = 12 * 128;
    if (fine > 119 * 128) fine = 119 * 128;

    int semi = fine >> 7;
    int frac = fine & 127;
    int oct = (semi / 12) - 1;
    int idx = semi % 12;
    if (oct < 0) oct = 0;
    if (oct > 7) oct = 7;

    int f0 = opl_fnum[idx];
    int f1 = opl_fnum[idx + 1];
    int fnum = f0 + (((f1 - f0) * frac) >> 7);
    if (fnum > 1023) fnum = 1023;

    ov->reg_b0 = (uint8_t)((key_on ? 0x20 : 0x00) | ((oct & 7) << 2) | ((fnum >> 8) & 3));
    opl_write(0xA0 + (uint32_t)v, (uint8_t)(fnum & 0xFF));
    opl_write(0xB0 + (uint32_t)v, ov->reg_b0);
}

static void opl_key_off(int v) {
    opl_voice_t *ov = &opl_voices[v];
    if (!ov->in_use) return;
    ov->reg_b0 &= ~0x20u;
    opl_write(0xB0 + (uint32_t)v, ov->reg_b0);
    ov->in_use = 0;
}

static int opl_alloc_voice(void) {
    /* 1. Prefer free voice */
    for (int i = 0; i < NUM_OPL_VOICES; i++) {
        if (!opl_voices[i].in_use) return i;
    }
    /* 2. Steal oldest percussion voice first, else oldest melodic voice */
    int best = 0;
    uint32_t best_age = 0xFFFFFFFFu;
    for (int i = 0; i < NUM_OPL_VOICES; i++) {
        uint32_t score = opl_voices[i].age;
        if (opl_voices[i].mus_ch != 15) score += 0x10000000u;
        if (score < best_age) { best_age = score; best = i; }
    }
    opl_key_off(best);
    return best;
}

static void opl_load_voice_patch(int v, const genmidi_voice_t *gv) {
    uint8_t ms = opl_mod_slot[v];
    uint8_t cs = opl_car_slot[v];
    opl_write(0x20 + ms, gv->modulator.tremolo);
    opl_write(0x60 + ms, gv->modulator.attack);
    opl_write(0x80 + ms, gv->modulator.sustain);
    opl_write(0xE0 + ms, gv->modulator.waveform & 3);
    opl_write(0x20 + cs, gv->carrier.tremolo);
    opl_write(0x60 + cs, gv->carrier.attack);
    opl_write(0x80 + cs, gv->carrier.sustain);
    opl_write(0xE0 + cs, gv->carrier.waveform & 3);
    opl_write(0xC0 + (uint32_t)v, gv->feedback & 0x0F);
}

static void mus_note_on(int ch, int note, int vol) {
    if (!genmidi_loaded) return;
    int instr_idx;
    if (ch == 15) {
        if (note < 35 || note > 81) return;
        instr_idx = 128 + (note - 35);
    } else {
        instr_idx = mus_chans[ch].patch;
        if (instr_idx >= 128) return;
    }
    const genmidi_instr_t *ins = &genmidi[instr_idx];
    const genmidi_voice_t *gv = &ins->voices[0];

    int v = opl_alloc_voice();
    opl_voice_t *ov = &opl_voices[v];
    ov->in_use = 1;
    ov->mus_ch = ch;
    ov->note = note;
    ov->note_vol = vol;
    ov->age = opl_age_counter++;
    ov->gv = gv;

    int eff = (ins->flags & GENMIDI_FLAG_FIXED) ? (int)ins->fixed_note : note;
    if (ch != 15) eff += (int)gv->base_note_offset;
    while (eff < 0) eff += 12;
    while (eff > 127) eff -= 12;
    ov->eff_note = eff;

    /* Ensure clean retrigger */
    opl_write(0xB0 + (uint32_t)v, 0x00);
    opl_load_voice_patch(v, gv);
    opl_set_voice_volume(v);
    opl_set_voice_freq(v, 1);
}

static void mus_note_off(int ch, int note) {
    for (int i = 0; i < NUM_OPL_VOICES; i++) {
        if (opl_voices[i].in_use && opl_voices[i].mus_ch == ch && opl_voices[i].note == note) {
            opl_key_off(i);
        }
    }
}

static void mus_all_notes_off(int ch) {
    for (int i = 0; i < NUM_OPL_VOICES; i++) {
        if (opl_voices[i].in_use && (ch < 0 || opl_voices[i].mus_ch == ch)) {
            opl_key_off(i);
        }
    }
}

static void mus_tick(void) {
    if (!mus_playing || mus_paused || !cur_song) return;
    if (mus_delay > 0) {
        mus_delay--;
        return;
    }
    const uint8_t *d = cur_song->data;
    int end = cur_song->score_end;

    int safety = 0;
    while (mus_playing && mus_delay == 0 && safety++ < 256) {
        if (mus_pos >= end) {
            if (mus_looping) {
                mus_all_notes_off(-1);
                mus_pos = cur_song->score_start;
            } else {
                mus_all_notes_off(-1);
                mus_playing = 0;
            }
            return;
        }
        uint8_t ev = d[mus_pos++];
        int last = (ev & 0x80) != 0;
        int type = (ev >> 4) & 7;
        int ch   = ev & 15;

        switch (type) {
        case 0: /* Release note */
            if (mus_pos < end) {
                uint8_t b = d[mus_pos++];
                mus_note_off(ch, b & 0x7F);
            }
            break;
        case 1: /* Play note */
            if (mus_pos < end) {
                uint8_t b = d[mus_pos++];
                int note = b & 0x7F;
                int vol = mus_chans[ch].last_vol;
                if (b & 0x80) {
                    if (mus_pos < end) vol = d[mus_pos++] & 0x7F;
                    mus_chans[ch].last_vol = (uint8_t)vol;
                }
                mus_note_on(ch, note, vol);
            }
            break;
        case 2: /* Pitch wheel */
            if (mus_pos < end) {
                int pb = (int)d[mus_pos++] - 128;
                mus_chans[ch].bend = (int8_t)pb;
                for (int i = 0; i < NUM_OPL_VOICES; i++) {
                    if (opl_voices[i].in_use && opl_voices[i].mus_ch == ch)
                        opl_set_voice_freq(i, 1);
                }
            }
            break;
        case 3: /* System event */
            if (mus_pos < end) {
                uint8_t sys = d[mus_pos++];
                if (sys == 10 || sys == 11) {
                    mus_all_notes_off(ch);
                } else if (sys == 14) {
                    mus_chans[ch].volume = 127;
                    mus_chans[ch].expression = 127;
                    mus_chans[ch].bend = 0;
                }
            }
            break;
        case 4: /* Controller */
            if (mus_pos + 1 < end) {
                uint8_t ctrl = d[mus_pos++];
                uint8_t val  = d[mus_pos++];
                if (ctrl == 0) {
                    mus_chans[ch].patch = val & 0x7F;
                } else if (ctrl == 3) {
                    mus_chans[ch].volume = val & 0x7F;
                    for (int i = 0; i < NUM_OPL_VOICES; i++)
                        if (opl_voices[i].in_use && opl_voices[i].mus_ch == ch) opl_set_voice_volume(i);
                } else if (ctrl == 5) {
                    mus_chans[ch].expression = val & 0x7F;
                    for (int i = 0; i < NUM_OPL_VOICES; i++)
                        if (opl_voices[i].in_use && opl_voices[i].mus_ch == ch) opl_set_voice_volume(i);
                } else if (ctrl == 10 || ctrl == 11) {
                    mus_all_notes_off(ch);
                }
            }
            break;
        case 6: /* End of score */
            mus_all_notes_off(-1);
            if (mus_looping) {
                mus_pos = cur_song->score_start;
            } else {
                mus_playing = 0;
            }
            return;
        default:
            break;
        }

        if (last) {
            uint32_t dt = 0;
            while (mus_pos < end) {
                uint8_t b = d[mus_pos++];
                dt = (dt << 7) | (b & 0x7F);
                if (!(b & 0x80)) break;
            }
            mus_delay = (int)dt;
            if (mus_delay > 0) mus_delay--;
        }
    }
}

/* ---------------- 48 kHz Stereo Audio Thread ---------------- */
static int32_t opl_mix[WUP_SLICE_SRC];
static int16_t src16[WUP_SLICE_SRC * 2];
static int16_t out48[WUP_SLICE_OUT * 2];
static int16_t prev_l = 0, prev_r = 0;

static void render_audio_slice(void) {
    /* 1. Render OPL2 music into opl_mix (mono 16 kHz) in sub-blocks around 140 Hz MUS ticks */
    if (opl_inited && mus_playing && !mus_paused && cur_song) {
        int done = 0;
        while (done < WUP_SLICE_SRC) {
            int step = (int)((WUP_SYNTH_RATE - mus_tick_acc + 139u) / 140u);
            if (step < 1) step = 1;
            if (done + step > WUP_SLICE_SRC) step = WUP_SLICE_SRC - done;
            Chip__GenerateBlock2(&opl_chip, (Bitu)step, opl_mix + done);
            done += step;
            mus_tick_acc += (uint32_t)step * 140u;
            while (mus_tick_acc >= WUP_SYNTH_RATE) {
                mus_tick_acc -= WUP_SYNTH_RATE;
                mus_tick();
            }
        }
    } else {
        memset(opl_mix, 0, sizeof opl_mix);
    }

    /* 2. Start stereo buffer from OPL2 */
    for (int i = 0; i < WUP_SLICE_SRC; i++) {
        int32_t m = opl_mix[i] >> 1;
        if (m > 24000) m = 24000; else if (m < -24000) m = -24000;
        src16[2 * i]     = (int16_t)m;
        src16[2 * i + 1] = (int16_t)m;
    }

    /* 3. Mix all active DMX 8-bit unsigned SFX voices with stereo pan */
    for (int v = 0; v < NUM_SFX_VOICES; v++) {
        sfx_voice_t *sv = &sfx_voices[v];
        if (!sv->active || !sv->samples) continue;
        uint32_t ph = sv->phase;
        uint32_t st = sv->step;
        uint32_t end_ph = sv->length << 16;
        int lv = sv->lvol;
        int rv = sv->rvol;
        const uint8_t *smp = sv->samples;

        for (int i = 0; i < WUP_SLICE_SRC; i++) {
            if (ph >= end_ph) {
                sv->active = 0;
                break;
            }
            int32_t s = ((int32_t)smp[ph >> 16] - 128) << 7;
            int32_t l = (int32_t)src16[2 * i]     + ((s * lv) >> 7);
            int32_t r = (int32_t)src16[2 * i + 1] + ((s * rv) >> 7);
            if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
            if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
            src16[2 * i]     = (int16_t)l;
            src16[2 * i + 1] = (int16_t)r;
            ph += st;
        }
        sv->phase = ph;
    }
}

static void upsample_16_to_48(void) {
    /* Exact 3x linear interpolation: 160 stereo frames -> 480 stereo frames (no lock needed!) */
    for (int i = 0; i < WUP_SLICE_SRC; i++) {
        int32_t cl = src16[2 * i];
        int32_t cr = src16[2 * i + 1];
        int32_t dl = cl - prev_l;
        int32_t dr = cr - prev_r;
        /* (1/3) ~ 21845/65536, (2/3) ~ 43691/65536 */
        out48[6 * i + 0] = (int16_t)(prev_l + ((dl * 21845) >> 16));
        out48[6 * i + 1] = (int16_t)(prev_r + ((dr * 21845) >> 16));
        out48[6 * i + 2] = (int16_t)(prev_l + ((dl * 43691) >> 16));
        out48[6 * i + 3] = (int16_t)(prev_r + ((dr * 43691) >> 16));
        out48[6 * i + 4] = (int16_t)cl;
        out48[6 * i + 5] = (int16_t)cr;
        prev_l = (int16_t)cl;
        prev_r = (int16_t)cr;
    }
}

static void audio_thread_fn(void *arg) {
    (void)arg;
    while (audio_running) {
        if (!audio_hw_open) {
            wup_thread_sleep(10);
            continue;
        }
        if (wup_audio_queued() > 1440 || wup_audio_room() < WUP_SLICE_OUT) {
            wup_thread_sleep(4);
            continue;
        }
        audio_lock();
        render_audio_slice();
        audio_unlock();
        upsample_16_to_48();
        wup_audio_queue(out48, WUP_SLICE_OUT);
    }
}

static void ensure_audio_thread(void) {
    if (audio_inited) return;
    audio_inited = 1;
    memset(sfx_voices, 0, sizeof sfx_voices);
    audio_sem = wup_sem_new(1, 1);
    audio_hw_open = (!wup_doom_is_muted() && wup_audio_open() == 0) ? 1 : 0;
    audio_running = 1;
    audio_thr = wup_thread_start(audio_thread_fn, NULL, 16384, 1);
}

void wup_doom_audio_shutdown(void) {
    if (!audio_inited) return;
    audio_running = 0;
    if (audio_thr >= 0) {
        wup_thread_join(audio_thr, 1000);
        audio_thr = -1;
    }
    if (audio_hw_open) {
        wup_audio_close();
        audio_hw_open = 0;
    }
    if (audio_sem > 0) {
        wup_sem_free(audio_sem);
        audio_sem = -1;
    }
    audio_inited = 0;
}

/* ---------------- DG_sound_module (SFX) ---------------- */
static snddevice_t wup_sfx_devices[] = {
    SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER,
    SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32, SNDDEVICE_ADLIB, SNDDEVICE_PCSPEAKER
};

static boolean WUP_SFX_Init(boolean use_sfx_prefix) {
    sfx_use_prefix = use_sfx_prefix;
    ensure_audio_thread();
    return true;
}

static void WUP_SFX_Shutdown(void) {
    wup_doom_audio_shutdown();
}

static int WUP_SFX_GetLumpNum(sfxinfo_t *sfx) {
    char namebuf[16];
    if (sfx->link != NULL) sfx = sfx->link;
    if (sfx_use_prefix) snprintf(namebuf, sizeof namebuf, "ds%s", sfx->name);
    else                snprintf(namebuf, sizeof namebuf, "%s", sfx->name);
    return W_CheckNumForName(namebuf);
}

static void WUP_SFX_Update(void) {
    /* Lock-free fast path: only reclaim finished SFX lumps when needed */
    int any = 0;
    for (int i = 0; i < NUM_SFX_VOICES; i++) {
        if (!sfx_voices[i].active && sfx_voices[i].lump_ptr != NULL) { any = 1; break; }
    }
    if (!any) return;
    void *to_release[NUM_SFX_VOICES];
    int n = 0;
    audio_lock();
    for (int i = 0; i < NUM_SFX_VOICES; i++) {
        if (!sfx_voices[i].active && sfx_voices[i].lump_ptr != NULL) {
            to_release[n++] = sfx_voices[i].lump_ptr;
            sfx_voices[i].lump_ptr = NULL;
            sfx_voices[i].samples = NULL;
        }
    }
    audio_unlock();
    for (int i = 0; i < n; i++) release_lump_if_unused(to_release[i]);
}

static void WUP_SFX_UpdateParams(int handle, int vol, int sep) {
    /* Lock-free atomic 32-bit stores: zero mutex stalls during door/combat SFX! */
    int channel = handle - 1;
    if (channel < 0 || channel >= NUM_SFX_VOICES) return;
    int lv, rv;
    calc_stereo_vol(vol, sep, &lv, &rv);
    sfx_voices[channel].lvol = lv;
    sfx_voices[channel].rvol = rv;
}

static int WUP_SFX_StartSound(sfxinfo_t *sfxinfo, int channel, int vol, int sep) {
    if (channel < 0 || channel >= NUM_SFX_VOICES || !sfxinfo) return 0;
    int lumpnum = sfxinfo->lumpnum;
    if (lumpnum < 0) return 0;
    int lumplen = W_LumpLength(lumpnum);
    if (lumplen <= 8) return 0;

    uint8_t *data = (uint8_t *)W_CacheLumpNum(lumpnum, PU_STATIC);
    if (!data) return 0;

    /* DMX sound header: uint16 format(3), uint16 samplerate, uint32 length */
    uint16_t fmt  = (uint16_t)(data[0] | (data[1] << 8));
    uint16_t rate = (uint16_t)(data[2] | (data[3] << 8));
    uint32_t len  = (uint32_t)(data[4] | (data[5] << 8) | (data[6] << 16) | (data[7] << 24));
    if (fmt != 3 || rate == 0 || len <= 32) {
        release_lump_if_unused(data);
        return 0;
    }
    if ((int)(len + 8) > lumplen) len = (uint32_t)(lumplen - 8);
    /* DMX pads 16 bytes at start and 16 bytes at end */
    const uint8_t *samples = data + 8 + 16;
    uint32_t slen = len - 32;

    int lv, rv;
    calc_stereo_vol(vol, sep, &lv, &rv);
    uint32_t step = (uint32_t)(((uint64_t)rate << 16) / (uint32_t)WUP_SYNTH_RATE);

    audio_lock();
    void *old_ptr = sfx_voices[channel].lump_ptr;
    sfx_voices[channel].lump_ptr = data;
    sfx_voices[channel].samples  = samples;
    sfx_voices[channel].length   = slen;
    sfx_voices[channel].phase    = 0;
    sfx_voices[channel].step     = step;
    sfx_voices[channel].lvol     = lv;
    sfx_voices[channel].rvol     = rv;
    sfx_voices[channel].active   = 1;
    audio_unlock();

    if (old_ptr && old_ptr != data) release_lump_if_unused(old_ptr);
    trigger_sfx_rumble(sfxinfo->name);
    return channel + 1;
}

static void WUP_SFX_StopSound(int handle) {
    int channel = handle - 1;
    if (channel < 0 || channel >= NUM_SFX_VOICES) return;
    audio_lock();
    sfx_voices[channel].active = 0;
    void *old_ptr = sfx_voices[channel].lump_ptr;
    sfx_voices[channel].lump_ptr = NULL;
    sfx_voices[channel].samples = NULL;
    audio_unlock();
    if (old_ptr) release_lump_if_unused(old_ptr);
}

static boolean WUP_SFX_IsPlaying(int handle) {
    int channel = handle - 1;
    if (channel < 0 || channel >= NUM_SFX_VOICES) return false;
    return sfx_voices[channel].active ? true : false;
}

static void WUP_SFX_CacheSounds(sfxinfo_t *sounds, int num_sounds) {
    static const char *const core_sfx[] = {
        "gldhit", "stfhit", "bowshoot", "doropn", "dorcls",
        "itemup", "plrpai", "impsit", "impdth", "mumsit", "mumdth", "switch"
    };
    (void)sounds; (void)num_sounds;
    for (size_t i = 0; i < sizeof(core_sfx) / sizeof(core_sfx[0]); i++) {
        int lump = W_CheckNumForName(core_sfx[i]);
        if (lump >= 0) W_CacheLumpNum(lump, PU_CACHE);
    }
}


/* ---------------- DG_music_module (OPL2 .MUS) ---------------- */
static snddevice_t wup_mus_devices[] = {
    SNDDEVICE_ADLIB, SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GENMIDI,
    SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER, SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32
};

static boolean WUP_MUS_Init(void) {
    ensure_audio_thread();
    int lump = W_CheckNumForName("GENMIDI");
    if (lump >= 0 && W_LumpLength(lump) >= 8 + (int)sizeof(genmidi)) {
        uint8_t *raw = (uint8_t *)W_CacheLumpNum(lump, PU_CACHE);
        if (raw && memcmp(raw, "#OPL_II#", 8) == 0) {
            memcpy(genmidi, raw + 8, sizeof(genmidi));
            genmidi_loaded = 1;
        }
    }
    audio_lock();
    opl_reset_chip();
    audio_unlock();
    return true;
}

static void WUP_MUS_Shutdown(void) {
    audio_lock();
    mus_playing = 0;
    cur_song = NULL;
    if (opl_inited) mus_all_notes_off(-1);
    audio_unlock();
}

static void WUP_MUS_SetVolume(int volume) {
    if (volume < 0) volume = 0; else if (volume > 127) volume = 127;
    audio_lock();
    mus_master_vol = volume;
    for (int i = 0; i < NUM_OPL_VOICES; i++) {
        if (opl_voices[i].in_use) opl_set_voice_volume(i);
    }
    audio_unlock();
}

static void WUP_MUS_Pause(void) {
    audio_lock();
    mus_paused = 1;
    mus_all_notes_off(-1);
    audio_unlock();
}

static void WUP_MUS_Resume(void) {
    audio_lock();
    mus_paused = 0;
    audio_unlock();
}

static void *WUP_MUS_RegisterSong(void *data, int len) {
    if (!data || len < 16) return NULL;
    const uint8_t *b = (const uint8_t *)data;
    if (b[0] != 'M' || b[1] != 'U' || b[2] != 'S' || b[3] != 0x1A) return NULL;

    int score_len   = (int)(b[4] | (b[5] << 8));
    int score_start = (int)(b[6] | (b[7] << 8));
    if (score_start >= len) return NULL;
    int score_end = score_start + score_len;
    if (score_end > len) score_end = len;

    mus_song_t *song = (mus_song_t *)malloc(sizeof(mus_song_t));
    if (!song) return NULL;
    song->data = (uint8_t *)malloc((size_t)len);
    if (!song->data) { free(song); return NULL; }
    memcpy(song->data, data, (size_t)len);
    song->len = len;
    song->score_start = score_start;
    song->score_end = score_end;
    return song;
}

static void WUP_MUS_UnRegisterSong(void *handle) {
    if (!handle) return;
    mus_song_t *song = (mus_song_t *)handle;
    audio_lock();
    if (cur_song == song) {
        mus_playing = 0;
        cur_song = NULL;
        if (opl_inited) mus_all_notes_off(-1);
    }
    audio_unlock();
    free(song->data);
    free(song);
}

static void WUP_MUS_PlaySong(void *handle, boolean looping) {
    if (!handle) return;
    mus_song_t *song = (mus_song_t *)handle;
    audio_lock();
    opl_reset_chip();
    cur_song = song;
    mus_pos = song->score_start;
    mus_delay = 0;
    mus_tick_acc = 0;
    mus_looping = looping ? 1 : 0;
    mus_paused = 0;
    mus_playing = 1;
    audio_unlock();
}

static void WUP_MUS_StopSong(void) {
    audio_lock();
    mus_playing = 0;
    cur_song = NULL;
    if (opl_inited) mus_all_notes_off(-1);
    audio_unlock();
}

static boolean WUP_MUS_IsPlaying(void) {
    return mus_playing ? true : false;
}

static void WUP_MUS_Poll(void) {
}



/* Direct Chocolate Heretic i_sound.h API */
int snd_sfxdevice = SNDDEVICE_SB;
int snd_musicdevice = SNDDEVICE_ADLIB;
int snd_samplerate = 48000;
int snd_cachesize = 2 * 1024 * 1024;
int snd_maxslicetime_ms = 28;
char *snd_musiccmd = "";
int snd_pitchshift = 0;
char *snd_dmxoption = "";
int use_libsamplerate = 0;
float libsamplerate_scale = 0.65f;
int opl_io_port = 0x388;

void I_BindSoundVariables(void) {}
void I_SetOPLDriverVer(opl_driver_ver_t ver) { (void)ver; }
void I_OPL_DevMessages(char *buf, size_t len) { if (buf && len) buf[0] = 0; }
void I_InitTimidityConfig(void) {}

void I_InitSound(GameMission_t mission) {
    (void)mission;
    WUP_SFX_Init(false);
}
void I_ShutdownSound(void) { WUP_SFX_Shutdown(); }
int I_GetSfxLumpNum(sfxinfo_t *sfxinfo) { return WUP_SFX_GetLumpNum(sfxinfo); }
void I_UpdateSound(void) { WUP_SFX_Update(); }
void I_UpdateSoundParams(int channel, int vol, int sep) { WUP_SFX_UpdateParams(channel, vol, sep); }
int I_StartSound(sfxinfo_t *sfxinfo, int channel, int vol, int sep, int pitch) {
    (void)pitch;
    return WUP_SFX_StartSound(sfxinfo, channel, vol, sep);
}
void I_StopSound(int channel) { WUP_SFX_StopSound(channel); }
boolean I_SoundIsPlaying(int channel) { return WUP_SFX_IsPlaying(channel); }
void I_PrecacheSounds(sfxinfo_t *sounds, int num_sounds) { WUP_SFX_CacheSounds(sounds, num_sounds); }

void I_InitMusic(void) { WUP_MUS_Init(); }
void I_ShutdownMusic(void) { WUP_MUS_Shutdown(); }
void I_SetMusicVolume(int volume) { WUP_MUS_SetVolume(volume); }
void I_PauseSong(void) { WUP_MUS_Pause(); }
void I_ResumeSong(void) { WUP_MUS_Resume(); }
void *I_RegisterSong(void *data, int len) { return WUP_MUS_RegisterSong(data, len); }
void I_UnRegisterSong(void *handle) { WUP_MUS_UnRegisterSong(handle); }
void I_PlaySong(void *handle, boolean looping) { WUP_MUS_PlaySong(handle, looping); }
void I_StopSong(void) { WUP_MUS_StopSong(); }
boolean I_MusicIsPlaying(void) { return WUP_MUS_IsPlaying(); }
