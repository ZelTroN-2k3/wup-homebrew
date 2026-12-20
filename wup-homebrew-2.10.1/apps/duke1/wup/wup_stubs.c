/* wup_stubs.c: Minimal stubs for desktop/Shrapnel modules + pure-integer 48 kHz 6-voice
 * Enhanced Sound Engine (zero double/sin/exp overhead on ARM926EJ-S) & Rumble feedback. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include "dn1.h"
#include "port.h"

/* ---- Rumble hook implemented in pf_wup.c ---- */
extern void wup_duke_rumble(int ms);

/* ---- Case-insensitive string helpers ---- */
int strcasecmp_port(const char *a, const char *b) {
    while (*a && *b) {
        int d = tolower((unsigned char)*a) - tolower((unsigned char)*b);
        if (d) return d;
        a++; b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

int strncasecmp_port(const char *a, const char *b, int n) {
    for (int i = 0; i < n && (*a || *b); i++, a++, b++) {
        int d = tolower((unsigned char)*a) - tolower((unsigned char)*b);
        if (d) return d;
    }
    return 0;
}

/* ---- Logging stubs ---- */
const char *volatile port_step = "init";
void port_log_open(void) {}
void port_log(const char *fmt, ...) { (void)fmt; }
void port_log_step(const char *s) { port_step = s; }

/* ---- Shrapnel Packs / Patches stubs ---- */
Pack pack;
int  pack_open(const char *path, char *err, int errlen) {
    (void)path;
    if (err && errlen > 0) snprintf(err, (size_t)errlen, "Custom packs not enabled");
    return 0;
}
void pack_close(void) { memset(&pack, 0, sizeof pack); }
const uint8_t *pack_map(int index) { (void)index; return NULL; }
int  pack_is_last(int index) { (void)index; return 0; }
const char *pack_backdrop(int index, int which, const uint8_t **data, long *len) {
    (void)index; (void)which; if (data) *data = NULL; if (len) *len = 0; return NULL;
}
const char (*pack_note(int index))[PACK_NOTE_W + 1] { (void)index; return NULL; }
const char *pack_file_name(const char *stock) { return stock; }
int  pack_list(PackInfo *out, int max) { (void)out; (void)max; return 0; }
void pf_restart_pack(const char *path) { (void)path; }

const char *port_patch_extra = NULL;
int  port_patched = 0;
uint32_t port_patch_sig = 0;
void port_patch_map(const char *name, uint8_t *map, size_t len) { (void)name; (void)map; (void)len; }
const char *patch_backdrop(int which, const uint8_t **data, long *len) {
    (void)which; if (data) *data = NULL; if (len) *len = 0; return NULL;
}
const char (*patch_note(int index))[PACK_NOTE_W + 1] { (void)index; return NULL; }
void patch_save_note(void *f) { (void)f; }
void patch_restore_note(void *f) { (void)f; }
void patch_restore_warning(void) {}
int  patch_list(PatchInfo *out, int max) { (void)out; (void)max; return 0; }
int  patch_enabled(const char *file) { (void)file; return 0; }
void patch_set_enabled(const char *file, int on) { (void)file; (void)on; }

/* ---- Editor tile helper used by text_page_wide / HUD ---- */
int ed_core_used = 0;
int port_picture = -1;
void ed_tile(uint16_t t, uint8_t out[256]) {
    uint16_t base = (uint16_t)(0x4000u + t);
    for (int y = 0; y < 16; y++) {
        for (int b = 0; b < 2; b++) {
            uint16_t off = (uint16_t)(base + y * 2 + b);
            uint8_t p0 = ega_planes[0][off], p1 = ega_planes[1][off];
            uint8_t p2 = ega_planes[2][off], p3 = ega_planes[3][off];
            for (int bit = 0; bit < 8; bit++) {
                uint8_t m = (uint8_t)(0x80u >> bit);
                out[y * 16 + b * 8 + bit] =
                    (uint8_t)(((p0 & m) ? 1 : 0) | ((p1 & m) ? 2 : 0) |
                              ((p2 & m) ? 4 : 0) | ((p3 & m) ? 8 : 0));
            }
        }
    }
}

/* ============================================================================
 * Pure-Integer 48 kHz 6-Voice Enhanced Sound Engine (ARM926EJ-S optimized!)
 * Drives the authentic Duke Nukem 1 sound_ptr[48] PIT-divisor tables at
 * 1193182 / 8273 Hz (~144.226 Hz) with zero floating-point in the hot loop.
 * ============================================================================ */
extern const uint8_t *sound_ptr[48];
enum { K_SWEEP = 0, K_TONE = 1, K_NOISE = 2 };
static uint8_t  snd_kind[48];
static uint16_t snd_len[48];

#define NV 6
typedef struct {
    int      on, effect;
    int      pos;
    uint32_t inc;       /* 32-bit phase increment at 48 kHz */
    uint32_t inc_cur;   /* smoothed phase increment for sweeps */
    uint32_t ph, ph2;
    int32_t  env;       /* 0..16384 */
    int      gate, done;
    int32_t  lp;
    uint32_t age;
} int_voice_t;

static int_voice_t iv[NV];
static uint32_t    iv_age = 0;
static int32_t     iv_step_acc = 0;
static uint32_t    iv_lfsr = 0xACE1u;
static volatile int iv_q[16], iv_qh = 0, iv_qt = 0;

static inline uint16_t rd16_u(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

int port_sound_mixing(void) { return cfg.mode == MODE_ENHANCED && cfg.sound != SND_ORIGINAL; }
int port_sound_kind(int e)  { return (e >= 0 && e < 48) ? snd_kind[e] : -1; }

void port_sound_init(void) {
    for (int e = 0; e < 48; e++) {
        const uint8_t *p = sound_ptr[e];
        int n = 0, pairs = 0, small = 0, big = 0;
        uint32_t prev = 0;
        snd_kind[e] = K_TONE; snd_len[e] = 0;
        if (!p) continue;
        while (n < 600 && rd16_u(p + n * 2) != 0xFFFFu) {
            uint16_t d = rd16_u(p + n * 2);
            if (d) {
                uint32_t f = 1193182u / d;
                if (prev > 0) {
                    uint32_t hi = (f > prev) ? f : prev;
                    uint32_t lo = (f > prev) ? prev : f;
                    pairs++;
                    if (hi * 100u < lo * 107u) small++;
                    if (hi * 100u > lo * 155u) big++;
                }
                prev = f;
            }
            n++;
        }
        snd_len[e] = (uint16_t)n;
        if (pairs >= 4 && big * 4 >= pairs) snd_kind[e] = K_NOISE;
        else if (pairs >= 4 && small * 10 >= pairs * 6) snd_kind[e] = K_SWEEP;
        else snd_kind[e] = K_TONE;
    }
}

void port_sound_play(int n) {
    if (!port_sound_mixing() || n < 0 || n >= 48 || !sound_ptr[n]) return;
    /* Subtle GamePad haptic rumble for noisy/explosive effects */
    if (snd_kind[n] == K_NOISE) wup_duke_rumble(55);
    pf_audio_lock();
    int nt = (iv_qt + 1) & 15;
    if (nt != iv_qh) { iv_q[iv_qt] = n; iv_qt = nt; }
    pf_audio_unlock();
}

static void start_iv(int e) {
    int pick = -1;
    uint32_t oldest = 0xFFFFFFFFu;
    for (int i = 0; i < NV; i++) if (iv[i].on && iv[i].effect == e) { pick = i; break; }
    if (pick < 0) for (int i = 0; i < NV; i++) if (!iv[i].on) { pick = i; break; }
    if (pick < 0) for (int i = 0; i < NV; i++) if (iv[i].age < oldest) { oldest = iv[i].age; pick = i; }
    memset(&iv[pick], 0, sizeof iv[pick]);
    iv[pick].on = 1; iv[pick].effect = e; iv[pick].pos = -1; iv[pick].age = ++iv_age;
}

static uint32_t div_to_inc48(uint16_t d) {
    if (d < 130) d = 130; /* cap ~9.1 kHz */
    /* inc = (1193182 / d) * 2^32 / 48000 = 106758272089 / d */
    return (uint32_t)(106758272089ULL / (uint64_t)d);
}

static void step_ivs(void) {
    for (int i = 0; i < NV; i++) {
        int_voice_t *w = &iv[i];
        if (!w->on || w->done) continue;
        w->pos++;
        uint16_t d = rd16_u(sound_ptr[w->effect] + w->pos * 2);
        if (d == 0xFFFFu || w->pos >= snd_len[w->effect]) { w->done = 1; w->gate = 0; continue; }
        if (d == 0) { w->gate = 0; continue; }
        w->inc = div_to_inc48(d);
        if (!w->gate && w->env < 128) w->inc_cur = w->inc;
        w->gate = 1;
    }
}

int port_sound_busy(void) {
    if (iv_qh != iv_qt) return 1;
    for (int i = 0; i < NV; i++) if (iv[i].on) return 1;
    return 0;
}

/* Triangle wave (-8192..8192) from 32-bit phase */
static inline int32_t tri_wave(uint32_t ph) {
    int32_t p = (int32_t)(ph >> 17); /* 0..32767 */
    return (p < 16384) ? (p - 8192) : (24575 - p);
}

void port_sound_render(int16_t *buf, int n, int rate) {
    (void)rate;
    /* 48000 * 8273 / 1193182 = 332.811 -> 333 samples per PIT step */
    int hifi = (cfg.sound == SND_HIFI);
    while (iv_qh != iv_qt) { start_iv(iv_q[iv_qh]); iv_qh = (iv_qh + 1) & 15; }

    for (int i = 0; i < n; i++) {
        if (iv_step_acc <= 0) { step_ivs(); iv_step_acc += 333; }
        iv_step_acc--;

        int32_t mix = 0;
        if (sound_enabled) {
            for (int k = 0; k < NV; k++) {
                int_voice_t *w = &iv[k];
                if (!w->on) continue;
                if (!hifi) {
                    if (w->gate) {
                        w->ph += w->inc;
                        mix += (w->ph & 0x80000000u) ? 2600 : -2600;
                    }
                    if (w->done) w->on = 0;
                } else {
                    int32_t target = w->gate ? 16384 : 0;
                    if (w->env < target) { w->env += 220; if (w->env > target) w->env = target; }
                    else if (w->env > target) { w->env -= 32; if (w->env < target) w->env = target; }
                    if (w->done && w->env <= 16) { w->on = 0; continue; }
                    if (w->env <= 16) continue;

                    uint8_t kd = snd_kind[w->effect];
                    if (kd == K_SWEEP) {
                        w->inc_cur += (int32_t)(w->inc - w->inc_cur) >> 5;
                    } else {
                        w->inc_cur = w->inc;
                    }
                    w->ph += w->inc_cur;
                    int32_t smp = 0;
                    if (kd == K_SWEEP) {
                        smp = tri_wave(w->ph);
                    } else if (kd == K_TONE) {
                        w->ph2 += w->inc_cur + (w->inc_cur >> 8);
                        int32_t s1 = (w->ph  & 0x80000000u) ? 4800 : -4800;
                        int32_t s2 = (w->ph2 & 0x80000000u) ? 3200 : -3200;
                        smp = (s1 + s2 + tri_wave(w->ph)) >> 1;
                    } else {
                        iv_lfsr ^= iv_lfsr << 13; iv_lfsr ^= iv_lfsr >> 17; iv_lfsr ^= iv_lfsr << 5;
                        int32_t rn = (int32_t)((int16_t)(iv_lfsr >> 16)) >> 2;
                        w->lp += (rn - w->lp) >> 2;
                        smp = w->lp + (tri_wave(w->ph) >> 2);
                    }
                    mix += (smp * (w->env >> 6)) >> 9;
                }
            }
        }
        if (cfg.volume < 5) mix = (mix * cfg.volume) / 5;
        if (mix > 28000) mix = 28000;
        else if (mix < -28000) mix = -28000;
        buf[i] = (int16_t)mix;
    }
}
