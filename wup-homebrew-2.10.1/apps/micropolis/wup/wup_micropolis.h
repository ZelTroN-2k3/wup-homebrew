#pragma once
#include <stdint.h>

/* Audio, Ambient Synth Music & Rumble */
void mp_audio_init(int muted);
void mp_audio_shutdown(void);
void mp_audio_play(const char *name);
void mp_audio_set_music(int on);
int  mp_audio_get_music(void);
void mp_audio_set_mood(int night_mode); /* 0 = day/upbeat, 1 = dusk/chill, 2 = night/ambient */
void mp_audio_play_thunder(void);
void mp_audio_play_chime(int positive);
void mp_rumble_pulse(int ms);
void mp_rumble_tick(void);

/* Simulation Glue / Save / Load (0 = Auto-save, 1..6 = Slots) / Loans / Scenarios */
#define MP_SAVE_SLOTS 6

void mp_sim_boot(void);
void mp_sim_new_city(int difficulty);
int  mp_sim_load_scenario(int snro_id);
int  mp_sim_save_slot(int slot);        /* 0 = autosave, 1..6 = manual */
int  mp_sim_load_slot(int slot);
int  mp_sim_slot_exists(int slot, char *info_out, int info_sz);
int  mp_sim_delete_slot(int slot);

/* Municipal Bonds / Loans (max 3 x $10,000 at 5% annual interest) */
#define MP_MAX_LOANS   3
#define MP_LOAN_AMOUNT 10000
#define MP_LOAN_INT    500
extern int mp_loan_count;
int  mp_sim_take_loan(void);
int  mp_sim_repay_loan(void);

/* Preferences persisted in /save/micropolis/prefs.cfg */
typedef struct {
    int theme_light;   /* 0 = Sombre Pro, 1 = Clair Moderne */
    int pal_modern;    /* 1 = Moderne HD, 0 = Classique 1989 */
    int time_mode;     /* 0 = Auto, 1 = Jour, 2 = Crepuscule, 3 = Nuit */
    int weather_mode;  /* 0 = Auto, 1 = Soleil, 2 = Nuages, 3 = Pluie, 4 = Orage */
    int smooth_2x;     /* 1 = Scale2x smooth, 0 = Pixel sharp */
    int music_on;      /* 1 = Synth ambient music ON */
    int sfx_on;        /* 1 = SFX ON */
    int auto_doze;     /* 1 = Auto-Bulldoze */
    int auto_save;     /* 1 = Auto-save every 2 years */
} mp_prefs_t;

extern mp_prefs_t mp_prefs;
void mp_prefs_load(void);
void mp_prefs_save(void);

/* UI Feedback buffers populated by sim callbacks */
extern char mp_ticker_msg[128];
extern uint32_t mp_ticker_time_ms;
extern char mp_query_line1[96];
extern char mp_query_line2[96];
extern int  mp_query_active;
extern int  mp_query_tx, mp_query_ty;
extern int  mp_autogoto_pending;
extern int  mp_autogoto_tx, mp_autogoto_ty;
extern int  mp_shake_frames;
extern int  mp_scenario_result; /* 0 = none, 1 = win, -1 = lose */
extern char mp_city_name[32];

/* Helper to read current French month name & problem names */
const char *mp_month_fr(int m);
const char *mp_class_fr(int cls);
const char *mp_problem_fr(int prob_idx);
const char *mp_next_city_preset(void);
