/* Rhythm Pad pour Wii U GamePad (854x480 RGB565).
 * Jeu de rythme musical 4 voies avec moteur audio polyphonique 48 kHz temps reel
 * (melodie + basse + percussion + chime), 4 pistes originales (112 a 164 BPM),
 * jouable au tactile (4 pads lumineux) OU boutons (Gauche/Haut/X/A ou ZL/L/R/ZR),
 * LED HOME synchronisee sur le tempo, vibrations et rang S/A/B/C. */
#include <stdio.h>
#include <string.h>
#include "wup.h"
#include "../common/draw2d.h"

WUP_APP("Rhythm Pad");

#define NUM_SONGS   4
#define MAX_NOTES   240
#define LANE_X0     152
#define LANE_W      136
#define HIT_Y       382
#define AUDIO_SR    48000
#define AUDIO_CHUNK 480   /* 10 ms */

typedef struct {
    int time_ms;
    int lane;     /* 0..3 */
    int state;    /* 0 pending, 1 hit, 2 missed */
    int freq;     /* melodic frequency Hz */
} note_t;

typedef struct {
    const char *title;
    const char *diff;
    int bpm;
    int bars;
    const int *melody; /* 16 eighth-note steps per loop, Hz (0 = rest) */
    const int *bass;   /* 8 quarter-note steps per loop, Hz */
    const int *lanes;  /* 16 steps: 0..3 or -1 rest */
} song_t;

/* 4 original catchy synth patterns */
static const int M0[16] = { 523,0,659,0, 784,0,659,0, 587,0,698,0, 784,0,880,0 };
static const int B0[8]  = { 131,131, 165,165, 147,147, 196,196 };
static const int L0[16] = { 0,-1,1,-1, 2,-1,1,-1, 3,-1,2,-1, 1,-1,3,-1 };

static const int M1[16] = { 440,523,659,0, 587,523,440,0, 392,494,587,659, 784,659,587,0 };
static const int B1[8]  = { 110,110, 131,131, 98,98, 147,165 };
static const int L1[16] = { 0,1,2,-1, 3,2,0,-1, 1,2,3,2, 1,0,2,-1 };

static const int M2[16] = { 659,784,880,784, 659,587,523,0, 587,659,784,880, 1047,880,784,659 };
static const int B2[8]  = { 165,165, 131,131, 147,147, 196,165 };
static const int L2[16] = { 0,1,2,1, 0,3,2,-1, 1,2,3,2, 3,1,2,0 };

static const int M3[16] = { 587,698,880,1047, 880,698,587,880, 659,784,988,1175, 1047,988,880,784 };
static const int B3[8]  = { 147,147, 175,175, 165,165, 196,220 };
static const int L3[16] = { 0,1,2,3, 2,1,0,3, 1,2,3,0, 3,2,1,0 };

static const song_t SONGS[NUM_SONGS] = {
    { "Neon Groove", "FACILE  112 BPM", 112, 8,  M0, B0, L0 },
    { "Cyber Pulse", "NORMAL  130 BPM", 130, 10, M1, B1, L1 },
    { "Pixel Rush",  "RAPIDE  148 BPM", 148, 11, M2, B2, L2 },
    { "Hyper Beat",  "EXPERT  164 BPM", 164, 12, M3, B3, L3 },
};

static const px_t LANE_COL[4] = {
    RGB(0, 215, 255),
    RGB(66, 232, 112),
    RGB(255, 214, 52),
    RGB(255, 76, 162)
};
static const char *LANE_KEY[4] = { "< / ZL", "^ / L", "X / R", "A / ZR" };

static note_t notes[MAX_NOTES];
static int note_cnt = 0;
static int song_idx = 0, song_end_ms = 0;
static int state = 0; /* 0 menu, 1 playing, 2 result */
static int score = 0, combo = 0, max_combo = 0;
static int cnt_perf = 0, cnt_good = 0, cnt_miss = 0;
static int best_scores[NUM_SONGS];

static int lane_flash[4] = { 0, 0, 0, 0 };
static int judge_t = 0;
static char judge_txt[24] = "";
static px_t judge_col = 0xFFFF;
static int rumble_t = 0;

/* Real-time synth state */
static int audio_ok = 0, audio_muted = 0;
static uint32_t ph_mel = 0, ph_bas = 0, ph_hit = 0, ph_kick = 0, lfsr = 0xACE1u;
static uint32_t st_mel = 0, st_bas = 0, st_hit = 0;
static int env_mel = 0, env_bas = 0, env_hit = 0, env_kick = 0, env_hat = 0;
static int kick_hz = 130;
static int64_t song_samples = 0;
static int last_step = -1;
static int16_t pcm[AUDIO_CHUNK * 2];

static void load_best(void) {
    memset(best_scores, 0, sizeof best_scores);
    if (!wup_fs_ok()) return;
    fs_read("/save/rhythm_pad/best.dat", 0, best_scores, sizeof best_scores);
}
static void save_best(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/rhythm_pad");
    fs_write("/save/rhythm_pad/best.dat", best_scores, sizeof best_scores);
}

static uint32_t hz_step(int hz) {
    if (hz < 30) return 0;
    return (uint32_t)(((uint64_t)(uint32_t)hz << 32) / AUDIO_SR);
}

static void build_chart(int sidx) {
    const song_t *s = &SONGS[sidx];
    int step_ms = 30000 / s->bpm; /* 1 eighth-note in ms */
    note_cnt = 0;
    int lead_in = 1400; /* 1.4s lead-in */
    int total_steps = s->bars * 8;
    for (int st = 0; st < total_steps && note_cnt < MAX_NOTES; st++) {
        int pat = st & 15;
        int ln = s->lanes[pat];
        if (ln >= 0) {
            /* Subtle variation every 2 loops */
            if ((st / 16) & 1) ln = (ln + 1) & 3;
            notes[note_cnt].time_ms = lead_in + st * step_ms;
            notes[note_cnt].lane = ln;
            notes[note_cnt].state = 0;
            notes[note_cnt].freq = s->melody[pat] ? s->melody[pat] : 523;
            note_cnt++;
        }
    }
    song_end_ms = lead_in + total_steps * step_ms + 1200;
}

static void start_song(int sidx) {
    song_idx = sidx;
    build_chart(sidx);
    state = 1;
    score = combo = max_combo = 0;
    cnt_perf = cnt_good = cnt_miss = 0;
    song_samples = 0;
    last_step = -1;
    env_mel = env_bas = env_hit = env_kick = env_hat = 0;
    judge_t = 0;
    memset(lane_flash, 0, sizeof lane_flash);
}

static void trigger_hit_sfx(int freq, int good) {
    st_hit = hz_step(good ? freq : 170);
    ph_hit = 0;
    env_hit = good ? 22000 : 14000;
}

static void pump_audio(void) {
    if (!audio_ok || audio_muted) return;
    const song_t *s = &SONGS[song_idx];
    int step_ms = 30000 / s->bpm;

    while (wup_audio_room() >= AUDIO_CHUNK && wup_audio_queued() < AUDIO_CHUNK * 4) {
        for (int i = 0; i < AUDIO_CHUNK; i++) {
            if (state == 1) {
                int ms = (int)((song_samples * 1000) / AUDIO_SR);
                int rel = ms - 1400;
                if (rel >= 0 && ms < song_end_ms - 800) {
                    int st = rel / step_ms;
                    if (st != last_step) {
                        last_step = st;
                        int pat = st & 15;
                        int mf = s->melody[pat];
                        if (mf > 0) { st_mel = hz_step(mf); env_mel = 20000; }
                        if ((st & 1) == 0) {
                            int bf = s->bass[(st >> 1) & 7];
                            st_bas = hz_step(bf);
                            env_bas = 22000;
                            /* Kick on beat 0/2, hihat on 1/3 */
                            if ((st & 2) == 0) { env_kick = 26000; kick_hz = 145; ph_kick = 0; }
                            else { env_hat = 12000; }
                            wup_home_led(((st & 2) == 0) ? 90 : 25);
                        } else {
                            wup_home_led(0);
                        }
                    }
                }
                song_samples++;
            }

            int32_t mix = 0;
            /* Melody (warm pulse/triangle blend) */
            if (env_mel > 10) {
                ph_mel += st_mel;
                uint32_t p = ph_mel >> 16;
                int tri = (p < 32768u) ? (int)(p * 2u) - 32768 : 32767 - (int)((p - 32768u) * 2u);
                int sq  = (ph_mel < 0x55555555u) ? 20000 : -20000;
                mix += ((tri + sq) >> 1) * env_mel >> 17;
                env_mel = (env_mel * 9992) / 10000;
            }
            /* Bass */
            if (env_bas > 10) {
                ph_bas += st_bas;
                int bwave = (ph_bas < 0x80000000u) ? 22000 : -22000;
                mix += (bwave * env_bas) >> 17;
                env_bas = (env_bas * 9994) / 10000;
            }
            /* Kick drum */
            if (env_kick > 10) {
                ph_kick += hz_step(kick_hz);
                int kw = (ph_kick < 0x80000000u) ? 24000 : -24000;
                mix += (kw * env_kick) >> 17;
                env_kick = (env_kick * 9975) / 10000;
                if ((i & 31) == 0 && kick_hz > 42) kick_hz -= 2;
            }
            /* Hi-hat noise */
            if (env_hat > 10) {
                uint32_t bit = ((lfsr >> 0) ^ (lfsr >> 2) ^ (lfsr >> 3) ^ (lfsr >> 5)) & 1u;
                lfsr = (lfsr >> 1) | (bit << 15);
                int nw = (int)(lfsr & 0xFFFFu) - 32768;
                mix += (nw * env_hat) >> 18;
                env_hat = (env_hat * 9940) / 10000;
            }
            /* Hit chime */
            if (env_hit > 10) {
                ph_hit += st_hit;
                uint32_t p = ph_hit >> 16;
                int tw = (p < 32768u) ? (int)(p * 2u) - 32768 : 32767 - (int)((p - 32768u) * 2u);
                mix += (tw * env_hit) >> 17;
                env_hit = (env_hit * 9986) / 10000;
            }

            if (mix > 28000) mix = 28000;
            if (mix < -28000) mix = -28000;
            pcm[2 * i] = pcm[2 * i + 1] = (int16_t)mix;
        }
        wup_audio_queue(pcm, AUDIO_CHUNK);
    }
}

static int song_time_ms(void) {
    return (int)((song_samples * 1000) / AUDIO_SR);
}

static void press_lane(int lane) {
    lane_flash[lane] = 10;
    int now = song_time_ms();
    int best_i = -1, best_err = 9999;
    for (int i = 0; i < note_cnt; i++) {
        if (notes[i].state != 0 || notes[i].lane != lane) continue;
        int err = notes[i].time_ms - now;
        if (err < 0) err = -err;
        if (err < best_err && err <= 135) {
            best_err = err;
            best_i = i;
        }
    }
    if (best_i < 0) {
        combo = 0;
        snprintf(judge_txt, sizeof judge_txt, "HORS TEMPO");
        judge_col = RGB(190, 110, 110);
        judge_t = 24;
        trigger_hit_sfx(170, 0);
        return;
    }

    notes[best_i].state = 1;
    combo++;
    if (combo > max_combo) max_combo = combo;
    int mult = (combo >= 35) ? 4 : (combo >= 20 ? 3 : (combo >= 10 ? 2 : 1));
    if (best_err <= 60) {
        cnt_perf++;
        score += 300 * mult;
        snprintf(judge_txt, sizeof judge_txt, mult == 4 ? "FIEVRE PARFAIT!" : "PARFAIT !");
        judge_col = RGB(255, 232, 72);
        if (mult >= 3) { wup_rumble(1); rumble_t = 2; }
    } else {
        cnt_good++;
        score += 150 * mult;
        snprintf(judge_txt, sizeof judge_txt, "BIEN !");
        judge_col = RGB(96, 240, 140);
    }
    judge_t = 26;
    trigger_hit_sfx(notes[best_i].freq * 2, 1);
}

static void render(void) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(14, 10, 32), C24(8, 6, 18));

    /* 4 Highway lanes */
    for (int l = 0; l < 4; l++) {
        int lx = LANE_X0 + l * LANE_W;
        px_t bg = (l & 1) ? RGB(20, 18, 42) : RGB(24, 22, 48);
        gfx_fill(lx, 0, LANE_W - 4, GFX_H, bg);
        if (lane_flash[l] > 0) {
            gfx_fill_a(lx, 0, LANE_W - 4, GFX_H, LANE_COL[l], lane_flash[l] * 10);
        }
        gfx_fill(lx + LANE_W - 4, 0, 4, GFX_H, RGB(38, 36, 74));
    }

    /* Hit zone line */
    gfx_fill(LANE_X0 - 8, HIT_Y - 3, LANE_W * 4 + 12, 6, RGB(230, 238, 255));

    /* 4 Touch pads at bottom */
    for (int l = 0; l < 4; l++) {
        int lx = LANE_X0 + l * LANE_W + 6;
        int lit = lane_flash[l] > 0;
        px_t c = lit ? RGB(255, 255, 255) : LANE_COL[l];
        gfx_rrect(lx, HIT_Y - 22, LANE_W - 16, 94, 14, c, lit ? 220 : 72);
        gfx_rrect_outline(lx, HIT_Y - 22, LANE_W - 16, 94, 14, 3, LANE_COL[l]);
        gfx_text_c(&font_small, lx + (LANE_W - 16) / 2, HIT_Y + 56, LANE_KEY[l], RGB(240, 245, 255));
    }

    /* Falling notes */
    if (state == 1) {
        int now = song_time_ms();
        /* 1000 ms travel = 390 px -> 0.39 px/ms */
        for (int i = 0; i < note_cnt; i++) {
            if (notes[i].state != 0) continue;
            int dt = notes[i].time_ms - now;
            if (dt > 1150 || dt < -160) continue;
            int y = HIT_Y - (dt * 39) / 100;
            int lx = LANE_X0 + notes[i].lane * LANE_W + 14;
            px_t c = LANE_COL[notes[i].lane];
            gfx_rrect(lx, y - 14, LANE_W - 32, 28, 10, c, 256);
            gfx_rrect(lx + 6, y - 8, LANE_W - 44, 8, 4, RGB(255, 255, 255), 160);
        }
    }

    /* Left HUD */
    char buf[40];
    gfx_rrect(12, 16, 128, 166, 12, RGB(20, 20, 44), 230);
    gfx_text_c(&font_small, 76, 40, "SCORE", RGB(165, 178, 218));
    snprintf(buf, sizeof buf, "%d", score);
    gfx_text_c(&font_label, 76, 70, buf, RGB(255, 228, 86));

    gfx_text_c(&font_small, 76, 104, "COMBO", RGB(165, 178, 218));
    snprintf(buf, sizeof buf, "%dx", combo);
    int mult = (combo >= 35) ? 4 : (combo >= 20 ? 3 : (combo >= 10 ? 2 : 1));
    gfx_text_c(&font_title, 76, 142, buf, mult == 4 ? RGB(255, 210, 60) : RGB(0, 224, 255));
    snprintf(buf, sizeof buf, "MULT x%d", mult);
    gfx_text_c(&font_small, 76, 168, buf, RGB(150, 240, 175));

    /* Right HUD */
    gfx_rrect(714, 16, 128, 172, 12, RGB(20, 20, 44), 230);
    gfx_text_c(&font_small, 778, 40, "PISTE", RGB(165, 178, 218));
    gfx_text_c(&font_small, 778, 64, SONGS[song_idx].title, RGB(255, 255, 255));
    if (state == 1 && song_end_ms > 0) {
        int pct = (song_time_ms() * 100) / song_end_ms;
        if (pct < 0) pct = 0; if (pct > 100) pct = 100;
        gfx_rrect(728, 84, 100, 12, 5, RGB(38, 40, 74), 256);
        if (pct > 0) gfx_rrect(730, 86, (pct * 96) / 100, 8, 4, RGB(0, 220, 255), 256);
        snprintf(buf, sizeof buf, "%d%%", pct);
        gfx_text_c(&font_small, 778, 118, buf, RGB(190, 210, 240));
    }
    gfx_rrect(726, 136, 104, 38, 8, RGB(168, 48, 52), 256);
    gfx_text_c(&font_small, 778, 160, "MENU [B]", RGB(255, 255, 255));

    if (judge_t > 0 && state == 1) {
        gfx_text_c(&font_title, 427, 250, judge_txt, judge_col);
    }

    /* Menu */
    if (state == 0) {
        gfx_rrect(122, 34, 610, 412, 20, RGB(16, 16, 36), 245);
        gfx_rrect_outline(122, 34, 610, 412, 20, 3, RGB(0, 218, 255));
        gfx_text_c(&font_title, 427, 82, "RHYTHM PAD", RGB(255, 220, 72));
        gfx_text_c(&font_small, 427, 108, "Tapez les 4 pads tactiles OU [< ^ X A] / [ZL L R ZR] en rythme !", RGB(195, 210, 240));

        for (int i = 0; i < NUM_SONGS; i++) {
            int y = 128 + i * 58;
            int sel = (i == song_idx);
            gfx_rrect(162, y, 530, 48, 12, sel ? RGB(42, 72, 138) : RGB(28, 30, 58), 256);
            if (sel) gfx_rrect_outline(162, y, 530, 48, 12, 2, LANE_COL[i]);
            gfx_text(&font_body, 182, y + 31, SONGS[i].title, RGB(255, 255, 255));
            gfx_text(&font_small, 370, y + 30, SONGS[i].diff, LANE_COL[i]);
            snprintf(buf, sizeof buf, "Rec: %d", best_scores[i]);
            gfx_text(&font_small, 565, y + 30, buf, RGB(255, 232, 120));
        }

        gfx_rrect(210, 372, 240, 52, 12, RGB(46, 182, 98), 256);
        gfx_text_c(&font_label, 330, 405, "JOUER [A]", RGB(255, 255, 255));
        gfx_rrect(476, 372, 166, 52, 12, RGB(176, 52, 52), 256);
        gfx_text_c(&font_body, 559, 405, "QUITTER", RGB(255, 255, 255));
    }

    /* Result screen */
    if (state == 2) {
        gfx_rrect(182, 76, 490, 326, 20, RGB(16, 16, 36), 245);
        gfx_rrect_outline(182, 76, 490, 326, 20, 3, RGB(255, 218, 68));
        int tot = cnt_perf + cnt_good + cnt_miss;
        int acc = tot > 0 ? ((cnt_perf * 100 + cnt_good * 65) / tot) : 0;
        const char *rank = acc >= 94 ? "RANG S" : acc >= 82 ? "RANG A" : acc >= 68 ? "RANG B" : "RANG C";
        px_t rc = acc >= 94 ? RGB(255, 224, 62) : acc >= 82 ? RGB(82, 245, 145) : RGB(120, 200, 255);

        gfx_text_c(&font_title, 427, 126, SONGS[song_idx].title, RGB(255, 255, 255));
        gfx_text_c(&font_title, 427, 168, rank, rc);
        snprintf(buf, sizeof buf, "SCORE : %d   (RECORD : %d)", score, best_scores[song_idx]);
        gfx_text_c(&font_body, 427, 212, buf, RGB(255, 232, 120));
        snprintf(buf, sizeof buf, "Parfait: %d   Bien: %d   Rate: %d", cnt_perf, cnt_good, cnt_miss);
        gfx_text_c(&font_small, 427, 248, buf, RGB(210, 225, 248));
        snprintf(buf, sizeof buf, "Precision : %d%%   |   Combo Max : %dx", acc, max_combo);
        gfx_text_c(&font_small, 427, 276, buf, RGB(140, 228, 255));

        gfx_rrect(226, 314, 184, 52, 12, RGB(46, 178, 96), 256);
        gfx_text_c(&font_body, 318, 347, "REJOUER [A]", RGB(255, 255, 255));
        gfx_rrect(444, 314, 184, 52, 12, RGB(70, 80, 118), 256);
        gfx_text_c(&font_body, 536, 347, "PISTES [B]", RGB(255, 255, 255));
    }

    gfx_present_all();
}

int main(void) {
    wup_screen();
    const wup_handoff_t *ho = wup_handoff();
    audio_muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;
    if (!audio_muted && wup_audio_open() == 0) audio_ok = 1;
    load_best();

    unsigned prev_b = wup_buttons();
    int t_was = 0;

    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & WUP_HOME) break;
        if (rumble_t > 0 && --rumble_t == 0) wup_rumble(0);
        if (judge_t > 0) judge_t--;
        for (int l = 0; l < 4; l++) if (lane_flash[l] > 0) lane_flash[l]--;

        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        int tapped = (td && !t_was);

        if (state == 0) {
            if (pr & WUP_UP)   song_idx = (song_idx + NUM_SONGS - 1) % NUM_SONGS;
            if (pr & WUP_DOWN) song_idx = (song_idx + 1) % NUM_SONGS;
            if (pr & WUP_A)    start_song(song_idx);
            if (pr & WUP_B)    break;
            if (tapped) {
                for (int i = 0; i < NUM_SONGS; i++) {
                    int y = 128 + i * 58;
                    if (tx >= 162 && tx <= 692 && ty >= y && ty <= y + 48) {
                        if (song_idx == i) start_song(i);
                        else song_idx = i;
                    }
                }
                if (tx >= 210 && tx <= 450 && ty >= 372 && ty <= 424) start_song(song_idx);
                if (tx >= 476 && tx <= 642 && ty >= 372 && ty <= 424) break;
            }
        } else if (state == 2) {
            if (pr & WUP_A) start_song(song_idx);
            if (pr & WUP_B) state = 0;
            if (tapped) {
                if (tx >= 226 && tx <= 410 && ty >= 314 && ty <= 366) start_song(song_idx);
                if (tx >= 444 && tx <= 628 && ty >= 314 && ty <= 366) state = 0;
            }
        } else {
            /* Playing */
            if ((pr & WUP_B) || (tapped && tx >= 720 && ty >= 132 && ty <= 180)) {
                state = 0; wup_home_led(0);
            } else {
                if (pr & (WUP_LEFT | WUP_ZL)) press_lane(0);
                if (pr & (WUP_UP   | WUP_L))  press_lane(1);
                if (pr & (WUP_X    | WUP_R))  press_lane(2);
                if (pr & (WUP_A    | WUP_ZR)) press_lane(3);
                if (tapped && tx >= LANE_X0 && tx < LANE_X0 + LANE_W * 4 && ty >= 260) {
                    int l = (tx - LANE_X0) / LANE_W;
                    if (l >= 0 && l < 4) press_lane(l);
                }

                /* Check missed notes */
                int now = song_time_ms();
                for (int i = 0; i < note_cnt; i++) {
                    if (notes[i].state == 0 && now - notes[i].time_ms > 140) {
                        notes[i].state = 2;
                        cnt_miss++;
                        combo = 0;
                        snprintf(judge_txt, sizeof judge_txt, "RATE !");
                        judge_col = RGB(255, 86, 86);
                        judge_t = 22;
                    }
                }
                if (!audio_ok || audio_muted) song_samples += 768; /* ~16ms fallback clock */
                if (now >= song_end_ms) {
                    state = 2;
                    wup_home_led(0);
                    if (score > best_scores[song_idx]) { best_scores[song_idx] = score; save_best(); }
                }
            }
        }

        pump_audio();
        t_was = td;
        render();
        wup_sleep(10);
    }

    wup_rumble(0);
    wup_home_led(0);
    if (audio_ok) wup_audio_close();
    return 0;
}
