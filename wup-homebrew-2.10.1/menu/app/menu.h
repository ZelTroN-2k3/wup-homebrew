/* The Homebrew Menu: what its two halves share. main.c: settings, the network, the services and starting apps;
 * ui.c: the screens (LVGL). */
#pragma once
#include <stdint.h>
#include "wup_lvgl.h"
#include "config.h"
#include "sys.h"
#include "apps.h"
#include "wuplink.h"
#include "wifi/wifi_hw.h"

typedef struct {
    config_t cfg;                          /* saved settings (config.h) */
    int share_auth, share_pass_set;        /* file sharing: a password is required / one is set */
    char ip[20];                           /* the pad's address, "" while not connected */
    int rssi, fs_ok;
    power_t power;
    const char *firmware, *storage;        /* Settings > System */
    char last_app[96];                     /* path of the last launched app (/config/last_app) */
} menu_t;
#define WIFI_PROFILES_MAX 6
typedef struct {
    char ssid[33];
    uint8_t ssid_len, secured, pad[2];
    uint8_t pmk[32];
    char country[3];
    uint8_t pad2;
} wifi_profile_t;
extern menu_t M;
#define TR(en, fr) (M.cfg.lang_fr ? (fr) : (en))
lv_color_t ui_accent_color(void);
void ui_haptic(void);

/* main.c */
void menu_save(void);                      /* the settings to flash */
void menu_dbg_temp(int on);                /* temporarily allow PC update server (TCP 28802) without Developer Mode */
void menu_share_save(void);
void menu_share_password(const char *pw);
void menu_poll(void);                      /* the network and the services: called from every waiting loop */
void menu_wait(int ms);                    /* draw, handle input and menu_poll for ms (not from inside an LVGL event) */
const char *menu_country(void);            /* the Wi-Fi country for the region chosen (automatic: the GamePad's own) */
int menu_europe(void);                     /* automatic picks Europe */
const char *menu_stream(void);             /* the Streamer, when the menu's loop ends; NULL = it will */
int menu_radio(void);                      /* the radio patched and up: 0 = ready */
int menu_connecting(void);                 /* autojoin in progress in the background */
const char *menu_connect(const wifi_net *n, const char *pass);   /* NULL = connected (the list shows it: a checkmark) */
const char *menu_connect_profile(const wifi_profile_t *p);        /* join a saved Wi-Fi profile directly using its PMK */
int menu_wifi_profiles(wifi_profile_t *out, int max);             /* list saved Wi-Fi profiles (most recent first) */
int menu_wifi_profile_find(const char *ssid, wifi_profile_t *out);
void menu_wifi_profile_delete(const char *ssid);
const char *menu_start(const char *wup_path);     /* start an app when the menu's loop ends; NULL = it will */
/* ui.c, for remote.c: the screen stack, a touch screen's title bar */
typedef void (*ui_screen_fn)(lv_obj_t *scr);
void ui_push(ui_screen_fn f), ui_pop(void), ui_home(void), ui_defer(void (*f)(void));
ui_screen_fn ui_top(void);                 /* the screen showing */
void ui_ask_text(const char *title, const char *hint, int min, int max, void (*done)(void));   /* the keyboard, pushed; done: from the loop */
const char *ui_text(void);                 /* what was typed */
lv_obj_t *ui_bar(lv_obj_t *scr, const char *title, lv_obj_t **left, lv_obj_t **after, lv_obj_t **right);
/* remote.c: the TV remote (the TV button, from home) */
void remote_screen(lv_obj_t *scr);
int remote_owns(ui_screen_fn f);           /* one of its screens */
/* clock.c */
typedef struct { const char *id, *name, *tz; } clock_zone_t;     /* tz: a POSIX TZ rule */
extern const clock_zone_t clock_zones[]; extern const int clock_nzones;
void clock_load(void), clock_network(int online), clock_set_zone(int i), clock_set_24h(int on);
void clock_step(int online);              /* the automatic time zone: from the menu's own loop only (a request, blocking) */
void clock_set_auto(int on), clock_set_ampm(int on);
int clock_auto(void), clock_ampm(void);
const char *clock_zone_name(void);
const char *tzdb_rule(const char *iana_name);      /* tzdb.c (tools/mktzdb.py): its POSIX TZ rule, or NULL */
int menu_reset(void (*tick)(void));    /* erase all content and settings (0 = done); tick: between sectors */
int clock_zone(void), clock_24h(void), clock_text(char *out, int n, int long_form);   /* clock_zone: -1, a zone not in the list (automatic) */
void sound_init(void), sound_click(void), sound_off(void), sound_note(int notice), sound_chime(void);   /* sound.c */
void menu_forget(void);                /* the saved Wi-Fi network: left and forgotten */
const char *menu_install_received(int run);       /* a .wup from the Netloader into /apps; run: and start it */
void menu_refresh_info(void);              /* firmware and storage texts */

/* ui.c */
void ui_start(int selected, unsigned flags);   /* flags: the hand-off block's (WUP_HO_UPD_*: updates found earlier) */
void ui_step(void);                        /* once per loop: the buttons LVGL does not know (X, Y), deferred work, status */
int ui_selected(void);
unsigned ui_updates(void);                 /* WUP_HO_UPD_* for the hand-off block (kept while apps run) */
int ui_busy(void);                         /* a job is running on its own thread (ui.c) */
int ui_asleep(void);                       /* the screen is turned off (sleep mode) */
