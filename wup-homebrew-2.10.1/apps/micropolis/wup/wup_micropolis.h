#pragma once
#include <stdint.h>

/* Audio & Rumble */
void mp_audio_init(int muted);
void mp_audio_shutdown(void);
void mp_audio_play(const char *name);
void mp_rumble_pulse(int ms);
void mp_rumble_tick(void);

/* Simulation Glue / Save / Load / Scenarios / UI Callbacks */
void mp_sim_boot(void);
void mp_sim_new_city(int difficulty);
int  mp_sim_load_scenario(int snro_id);
int  mp_sim_save_slot(int slot);
int  mp_sim_load_slot(int slot);
int  mp_sim_slot_exists(int slot, char *info_out, int info_sz);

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
