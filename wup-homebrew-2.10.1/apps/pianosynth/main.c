/* Piano / Synthe tactile pour Wii U GamePad (854x480 RGB565).
 * Clavier 2 octaves (14 touches blanches + 10 noires), glissando fluide au stylet,
 * moteur polyphonique 4 voix 48 kHz stereo temps reel, 4 instruments,
 * Octave -/+, Sustain, Demo melodiq, oscilloscope temps reel. */
#include <stdio.h>
#include <string.h>
#include "wup.h"

WUP_APP("Piano Synthe");

#define NUM_WHITE  14
#define NUM_KEYS   24
#define KX         14
#define KY         196
#define KW         59   /* 14 * 59 = 826 px */
#define KH         268
#define BW         36
#define BH         166

#define MAX_VOICES 4
#define CHUNK      480  /* 10 ms at 48 kHz */
#define SCOPE_W    210

typedef struct {
    uint32_t phase;
    uint32_t step;
    int32_t  env;     /* 0..65536 */
    int      stage;   /* 0 off, 1 attack, 2 decay/sustain, 3 release */
    int      key;     /* 0..23 */
    int      inst;    /* 0..3 */
    uint32_t age;
} voice_t;

static voice_t voices[MAX_VOICES];
static int16_t sin_tab[256];
static int16_t scope_buf[SCOPE_W];
static int16_t pcm_buf[CHUNK * 2];

static int inst_id = 0;      /* 0 Piano, 1 Synthe, 2 Orgue, 3 Basse */
static int octave  = 4;      /* 3, 4, 5 */
static int sustain = 1;      /* 1 = natural sustain ring */
static int audio_ok = 0;
static int cur_key = -1;
static int last_key = -1;
static int last_hz = 0;
static uint32_t voice_seq = 0;

/* Demo playback */
static int demo_on = 0, demo_idx = 0, demo_wait = 0;
static const int8_t DEMO_NOTES[] = { 0, 4, 7, 12, 16, 12, 7, 4, 2, 5, 9, 14, 11, 7, 4, 0, -1 };

static const char *INST_NAMES[4] = { "Piano", "Synthe", "Orgue", "Basse" };
static const char *NOTE_FR[12] = {
    "Do", "Do#", "Re", "Re#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si"
};
static const char *WHITE_FR[7] = { "Do", "Re", "Mi", "Fa", "Sol", "La", "Si" };

/* Frequencies in Hz * 16 for octave 4 (C4..B4) */
static const uint32_t FREQ4_X16[12] = {
    4186, 4435, 4699, 4978, 5274, 5588, 5920, 6272, 6645, 7040, 7459, 7902
};

/* White index (0..13) -> semitone (0..23) */
static const uint8_t WHITE_SEMI[NUM_WHITE] = {
    0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23
};

/* Black keys: semitone + white slot index (placed between white[slot] and white[slot+1]) */
typedef struct { uint8_t semi, slot; } bkey_t;
static const bkey_t BLACK_KEYS[10] = {
    {1, 0}, {3, 1}, {6, 3}, {8, 4}, {10, 5},
    {13, 7}, {15, 8}, {18, 10}, {20, 11}, {22, 12}
};

/* Pure integer 256-point sine table (Bhaskara approximation, <0.16% error) */
static void init_sintab(void) {
    for (int i = 0; i < 256; i++) {
        int q = i & 127; /* 0..127 maps to 0..pi */
        int32_t num = 4 * q * (128 - q);          /* 0..16384 */
        int32_t den = 5 * 16384 - num;            /* 65536..81920 */
        int32_t val = (int32_t)((int64_t)num * 32767 * 4 / den);
        if (val > 32767) val = 32767;
        sin_tab[i] = (i < 128) ? (int16_t)val : (int16_t)(-val);
    }
}

static uint32_t key_freq_x16(int key, int oct, int inst) {
    int semi = key % 12;
    int o = oct + key / 12;
    if (inst == 3) o--; /* Basse one octave lower */
    uint32_t f = FREQ4_X16[semi];
    int shift = o - 4;
    if (shift > 0) f <<= shift;
    else if (shift < 0) f >>= (-shift);
    return f;
}

static void note_on(int key) {
    if (key < 0 || key >= NUM_KEYS) return;
    /* Reuse same key or pick quietest/oldest voice */
    int slot = -1;
    for (int i = 0; i < MAX_VOICES; i++) {
        if (voices[i].stage == 0) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        for (int i = 1; i < MAX_VOICES; i++)
            if (voices[i].age < voices[slot].age) slot = i;
    }
    uint32_t fx16 = key_freq_x16(key, octave, inst_id);
    /* phase step in 32-bit phase accumulator: (freq * 2^32) / 48000 = (fx16 * 2^28) / 48000 */
    uint32_t step = (uint32_t)(((uint64_t)fx16 << 28) / 48000u);

    voices[slot].phase = 0;
    voices[slot].step  = step;
    voices[slot].env   = 0;
    voices[slot].stage = 1;
    voices[slot].key   = key;
    voices[slot].inst  = inst_id;
    voices[slot].age   = ++voice_seq;

    last_key = key;
    last_hz  = (int)((fx16 + 8) >> 4);
}

static void note_off_key(int key) {
    for (int i = 0; i < MAX_VOICES; i++) {
        if (voices[i].stage > 0 && voices[i].stage < 3 && voices[i].key == key) {
            voices[i].stage = 3;
        }
    }
}

static void all_notes_release(void) {
    for (int i = 0; i < MAX_VOICES; i++)
        if (voices[i].stage > 0) voices[i].stage = 3;
}

static int32_t synth_voice_sample(voice_t *v) {
    v->phase += v->step;
    uint8_t p1 = (uint8_t)(v->phase >> 24);
    uint8_t p2 = (uint8_t)(v->phase >> 23);
    uint8_t p3 = (uint8_t)((v->phase * 3u) >> 24);
    uint8_t p4 = (uint8_t)(v->phase >> 22);

    int32_t s = 0;
    if (v->inst == 0) {
        /* Piano: warm fundamental + 2nd & 3rd harmonics */
        s = (sin_tab[p1] * 10 + sin_tab[p2] * 4 + sin_tab[p3] * 2) >> 4;
    } else if (v->inst == 1) {
        /* Synthe: bright saw + sub-sine blend */
        int32_t saw = (int32_t)(v->phase >> 16) - 32768;
        int32_t sq  = (v->phase < 0x60000000u) ? 24000 : -24000;
        s = (saw * 3 + sq * 2 + sin_tab[p1] * 3) >> 3;
    } else if (v->inst == 2) {
        /* Orgue: drawbar additive harmonics */
        s = (sin_tab[p1] * 7 + sin_tab[p2] * 5 + sin_tab[p3] * 3 + sin_tab[p4] * 2) >> 4;
    } else {
        /* Basse: deep triangle + fundamental punch */
        uint32_t tp = v->phase >> 16;
        int32_t tri = (tp < 32768u) ? (int32_t)(tp * 2u) - 32768 : 32767 - (int32_t)((tp - 32768u) * 2u);
        s = (tri * 9 + sin_tab[p1] * 7) >> 4;
    }

    /* Envelope update */
    if (v->stage == 1) {
        int atk = (v->inst == 2) ? 650 : 1200;
        v->env += atk;
        if (v->env >= 65536) { v->env = 65536; v->stage = 2; }
    } else if (v->stage == 2) {
        if (v->inst == 0) {
            /* Piano natural decay even while held */
            v->env -= (v->env >> 14) + 1;
            if (v->env <= 0) { v->env = 0; v->stage = 0; }
        } else if (v->inst == 3) {
            v->env -= (v->env >> 13) + 1;
            if (v->env < 18000) v->env = 18000;
        }
    } else if (v->stage == 3) {
        int rel_shift = sustain ? 14 : 11;
        if (v->inst == 2 && !sustain) rel_shift = 10;
        v->env -= (v->env >> rel_shift) + (sustain ? 2 : 16);
        if (v->env <= 0) { v->env = 0; v->stage = 0; }
    }

    return (s * (v->env >> 8)) >> 8;
}

static void audio_pump(void) {
    if (!audio_ok) return;
    /* Keep ~1600 frames (~33 ms) queued for super-low-latency touch response */
    while (wup_audio_queued() < 1600 && wup_audio_room() >= CHUNK) {
        int sc_idx = 0;
        for (int i = 0; i < CHUNK; i++) {
            int32_t mix = 0;
            for (int v = 0; v < MAX_VOICES; v++) {
                if (voices[v].stage > 0) mix += synth_voice_sample(&voices[v]);
            }
            /* Gentle headroom scaling + clamp */
            mix = (mix * 5) >> 3;
            if (mix > 30000) mix = 30000;
            if (mix < -30000) mix = -30000;
            pcm_buf[2 * i] = pcm_buf[2 * i + 1] = (int16_t)mix;
            if ((i & 1) == 0 && sc_idx < SCOPE_W) scope_buf[sc_idx++] = (int16_t)mix;
        }
        wup_audio_queue(pcm_buf, CHUNK);
    }
}

static int hit_key(int tx, int ty) {
    if (ty < KY || ty >= KY + KH || tx < KX || tx >= KX + NUM_WHITE * KW) return -1;
    /* Check black keys first (they overlap white keys) */
    if (ty < KY + BH) {
        for (int i = 0; i < 10; i++) {
            int bx = KX + (BLACK_KEYS[i].slot + 1) * KW - BW / 2;
            if (tx >= bx && tx < bx + BW) return BLACK_KEYS[i].semi;
        }
    }
    int wi = (tx - KX) / KW;
    if (wi >= 0 && wi < NUM_WHITE) return WHITE_SEMI[wi];
    return -1;
}

static int key_is_sounding(int semi) {
    if (semi == cur_key) return 1;
    for (int i = 0; i < MAX_VOICES; i++)
        if (voices[i].stage > 0 && voices[i].key == semi && voices[i].env > 12000) return 1;
    return 0;
}

static void draw_btn(int x, int y, int w, int h, const char *s, int active, px_t acc) {
    px_t bg = active ? acc : RGB(28, 40, 66);
    gfx_rrect(x, y, w, h, 9, bg, 256);
    if (!active) gfx_rrect_outline(x, y, w, h, 9, 1, RGB(58, 78, 114));
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 5, s, RGB(242, 248, 255));
}

static void render(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(14, 20, 36), C24(22, 32, 56));

    /* Top Studio Panel */
    gfx_rrect(14, 12, 826, 172, 14, RGB(18, 26, 46), 240);
    gfx_rrect_outline(14, 12, 826, 172, 14, 1, RGB(50, 70, 108));

    gfx_text(&font_body, 28, 42, "PIANO SYNTHE", RGB(0, 204, 255));
    char nb[48];
    if (last_key >= 0) {
        int o = octave + last_key / 12 - (inst_id == 3 ? 1 : 0);
        snprintf(nb, sizeof nb, "Note: %s%d (%d Hz)", NOTE_FR[last_key % 12], o, last_hz);
    } else {
        snprintf(nb, sizeof nb, "Touchez les touches !");
    }
    gfx_text(&font_small, 28, 66, nb, RGB(180, 212, 245));

    /* Live Oscilloscope */
    int ox = 28, oy = 78, ow = SCOPE_W, oh = 92;
    gfx_rrect(ox, oy, ow, oh, 10, RGB(10, 16, 30), 256);
    gfx_rrect_outline(ox, oy, ow, oh, 10, 1, RGB(44, 72, 112));
    gfx_fill(ox + 4, oy + oh / 2, ow - 8, 1, RGB(28, 46, 74));
    for (int i = 1; i < ow - 6; i++) {
        int y0 = oy + oh / 2 - (scope_buf[i - 1] * (oh / 2 - 8)) / 32768;
        int y1 = oy + oh / 2 - (scope_buf[i]     * (oh / 2 - 8)) / 32768;
        int ymin = y0 < y1 ? y0 : y1;
        int h = (y0 < y1 ? y1 - y0 : y0 - y1) + 2;
        gfx_fill(ox + 3 + i, ymin, 2, h, RGB(0, 224, 255));
    }

    /* Instrument buttons (row 1) */
    gfx_text(&font_small, 256, 38, "Instrument (Y) :", RGB(145, 168, 204));
    for (int i = 0; i < 4; i++) {
        draw_btn(256 + i * 116, 46, 108, 42, INST_NAMES[i], inst_id == i, RGB(0, 148, 224));
    }

    /* Quit button top-right */
    draw_btn(726, 46, 100, 42, "Quitter", 1, RGB(178, 52, 56));

    /* Row 2: Octave -/+, Sustain, Demo, Accord */
    gfx_text(&font_small, 256, 114, "Octave (L / R) :", RGB(145, 168, 204));
    draw_btn(256, 122, 48, 44, "-", 0, RGB(0, 148, 224));
    snprintf(nb, sizeof nb, "Oct %d-%d", octave, octave + 1);
    gfx_rrect(310, 122, 92, 44, 9, RGB(24, 34, 58), 256);
    gfx_text_c(&font_small, 356, 149, nb, RGB(255, 255, 255));
    draw_btn(408, 122, 48, 44, "+", 0, RGB(0, 148, 224));

    draw_btn(474, 122, 134, 44, sustain ? "Sustain: ON (X)" : "Sustain: OFF (X)", sustain, RGB(126, 78, 224));
    draw_btn(620, 122, 100, 44, demo_on ? "Stop (A)" : "Demo (A)", demo_on, RGB(42, 172, 108));
    draw_btn(726, 122, 100, 44, "Accord (B)", 0, RGB(0, 148, 224));

    /* Keyboard frame */
    gfx_rrect(KX - 4, KY - 4, NUM_WHITE * KW + 8, KH + 8, 10, RGB(12, 16, 28), 256);

    /* White keys */
    for (int i = 0; i < NUM_WHITE; i++) {
        int x = KX + i * KW;
        int semi = WHITE_SEMI[i];
        int active = key_is_sounding(semi);
        px_t top = active ? RGB(118, 222, 255) : RGB(246, 248, 252);
        px_t bot = active ? RGB(42, 174, 236)  : RGB(222, 228, 238);
        gfx_rrect(x + 1, KY, KW - 2, KH, 7, bot, 256);
        gfx_rrect(x + 2, KY, KW - 4, KH - 10, 6, top, 256);
        gfx_fill(x + KW - 1, KY, 1, KH, RGB(130, 140, 160));

        /* Note label */
        px_t lc = active ? RGB(255, 255, 255) : RGB(80, 96, 124);
        gfx_text_c(&font_small, x + KW / 2, KY + KH - 20, WHITE_FR[i % 7], lc);
        if ((i % 7) == 0) {
            snprintf(nb, sizeof nb, "%d", octave + i / 7);
            gfx_text_c(&font_small, x + KW / 2, KY + KH - 40, nb, active ? RGB(230, 250, 255) : RGB(0, 138, 210));
        }
    }

    /* Black keys */
    for (int i = 0; i < 10; i++) {
        int bx = KX + (BLACK_KEYS[i].slot + 1) * KW - BW / 2;
        int active = key_is_sounding(BLACK_KEYS[i].semi);
        px_t body = active ? RGB(0, 166, 236) : RGB(24, 30, 44);
        px_t hi   = active ? RGB(86, 212, 255) : RGB(48, 58, 78);
        gfx_rrect(bx, KY, BW, BH, 6, body, 256);
        gfx_rrect(bx + 3, KY + 2, BW - 6, BH - 16, 4, hi, 256);
        gfx_rrect_outline(bx, KY, BW, BH, 6, 1, RGB(10, 14, 22));
    }
}

static int in_rect(int x, int y, int rx, int ry, int rw, int rh) {
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

int main(void) {
    wup_screen();
    init_sintab();
    memset(voices, 0, sizeof voices);
    memset(scope_buf, 0, sizeof scope_buf);

    const wup_handoff_t *ho = wup_handoff();
    int muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;
    if (!muted && wup_audio_open() == 0) audio_ok = 1;

    int prev_t = 0;

    for (;;) {
        unsigned trig = wup_pressed();
        int tx = 0, ty = 0;
        int t_now = wup_touch(&tx, &ty);
        int t_down = t_now && !prev_t;
        prev_t = t_now;

        if (trig & WUP_HOME) break;
        if (trig & WUP_Y) { inst_id = (inst_id + 1) & 3; }
        if (trig & WUP_X) { sustain ^= 1; }
        if ((trig & WUP_L) && octave > 3) { octave--; all_notes_release(); }
        if ((trig & WUP_R) && octave < 5) { octave++; all_notes_release(); }
        if (trig & WUP_A) {
            demo_on ^= 1; demo_idx = 0; demo_wait = 0;
            if (!demo_on) all_notes_release();
        }
        if (trig & WUP_B) {
            demo_on = 0; all_notes_release();
            note_on(0); note_on(4); note_on(7);
        }

        /* Top bar touch controls */
        if (t_down && ty < KY) {
            for (int i = 0; i < 4; i++)
                if (in_rect(tx, ty, 256 + i * 116, 46, 108, 42)) inst_id = i;
            if (in_rect(tx, ty, 726, 46, 100, 42)) break;
            if (in_rect(tx, ty, 726, 122, 100, 44)) {
                demo_on = 0; all_notes_release();
                note_on(0); note_on(4); note_on(7);
            }
            if (in_rect(tx, ty, 256, 122, 48, 44) && octave > 3) { octave--; all_notes_release(); }
            if (in_rect(tx, ty, 408, 122, 48, 44) && octave < 5) { octave++; all_notes_release(); }
            if (in_rect(tx, ty, 474, 122, 134, 44)) sustain ^= 1;
            if (in_rect(tx, ty, 620, 122, 100, 44)) {
                demo_on ^= 1; demo_idx = 0; demo_wait = 0;
                if (!demo_on) all_notes_release();
            }
        }

        /* Piano keyboard touch & smooth glissando */
        if (t_now && ty >= KY) {
            demo_on = 0;
            int k = hit_key(tx, ty);
            if (k != cur_key) {
                if (cur_key >= 0) note_off_key(cur_key);
                cur_key = k;
                if (cur_key >= 0) note_on(cur_key);
            }
        } else {
            if (cur_key >= 0) {
                note_off_key(cur_key);
                cur_key = -1;
            }
        }

        /* Demo melody sequencer */
        if (demo_on) {
            if (demo_wait > 0) {
                demo_wait--;
            } else {
                int n = DEMO_NOTES[demo_idx++];
                if (n < 0) {
                    demo_on = 0;
                    all_notes_release();
                } else {
                    all_notes_release();
                    note_on(n);
                    demo_wait = 13;
                }
            }
        }

        audio_pump();
        render();
        gfx_present_all();
        wup_vblank();
    }

    if (audio_ok) wup_audio_close();
    return 0;
}
