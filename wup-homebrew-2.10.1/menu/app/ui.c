/* The Homebrew Menu's screens, with LVGL's stock widgets and theme. Every screen is a function that builds it from
 * the current state; the screens in use are a stack (B goes back). Work that takes time (scanning, joining,
 * installing) never runs inside an LVGL event: the event defers it to ui_step(), in the menu's main loop. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include "menu.h"
#include "bootscreen.h"
#include "wup_hw.h"
#include "wup_ram.h"
#include "wupk.h"
#include "armcpu.h"
#include "wupfmt.h"
#include "dbgsrv.h"
#include "ftpd.h"
#include "httpd.h"
#include "catalog.h"
#include "release.h"
#include "version.h"
#include "folders.h"

typedef void (*screen_fn)(lv_obj_t *scr);
static void kb_screen(lv_obj_t *scr);
static void diag_screen(lv_obj_t *scr);
static void nfc_screen(lv_obj_t *scr);
static void netloader_screen(lv_obj_t *scr);
static void pc_upd_screen(lv_obj_t *scr);
static void pc_wait_screen(lv_obj_t *scr);
static void quick_screen(lv_obj_t *scr);
static void files_screen(lv_obj_t *scr);
static void wifi_profiles_screen(lv_obj_t *scr);
static void home_folder_screen(lv_obj_t *scr);
static void folder_pick_screen(lv_obj_t *scr);
static void store_folder_screen(lv_obj_t *scr);
static void open_folder_picker(int app_idx);
static void files_open(void);
static int last_app_index(void);
static void launch_app_idx(int idx);
static lv_obj_t *kb_obj;                           /* the keyboard on screen: its key selection clicks as it moves */
static screen_fn stack[8];
static int depth;                                  /* stack[depth] is showing; 0 = home */
static void (*deferred)(void);
static int home_sel;
static lv_obj_t *status, *pc_ico, *battery, *batt_lbl, *clk;      /* the title bar's PC link, Wi-Fi/charging, battery icon & %, clock */

static int touch_active(void) {
    return M.cfg.touch_off == 0;
}
static const uint32_t accent_hex[6] = { 0x2196f3, 0x0096c8, 0xe53935, 0x2e9e5b, 0x8e44ad, 0xf39c12 };
static lv_color_t accent_color(void) { return lv_color_hex(accent_hex[M.cfg.accent < 6 ? M.cfg.accent : 0]); }
lv_color_t ui_accent_color(void) { return accent_color(); }
static uint32_t haptic_until;
static int diag_rumble_on;
void ui_haptic(void) {
    if (!M.cfg.haptic || diag_rumble_on) return;
    hw_rumble(1);
    haptic_until = lv_tick_get() + 20;
    if (!haptic_until) haptic_until = 1;
}
static const char *accent_name(int i) {
    static const char *const en[6] = { "Blue", "Wii U Blue", "Red", "Green", "Purple", "Orange" };
    static const char *const fr[6] = { "Bleu", "Bleu Wii U", "Rouge", "Vert", "Violet", "Orange" };
    int k = (i >= 0 && i < 6) ? i : 0;
    return M.cfg.lang_fr ? fr[k] : en[k];
}
/* Auto-sleep & manual screen-off state */
static const uint32_t sleep_ms[4] = { 0, 60000, 180000, 300000 };
static uint32_t last_input_ms, sleep_guard_ms;
static int screen_asleep, screen_dimmed;
static const char *sleep_name(int i) {
    static const char *const en[4] = { "Never", "1 min", "3 min", "5 min" };
    static const char *const fr[4] = { "Jamais", "1 min", "3 min", "5 min" };
    int k = i & 3;
    return M.cfg.lang_fr ? fr[k] : en[k];
}
/* Favorites persisted in /config/favorites.txt */
static char favs[APPS_MAX][96];
static int fav_count;
static int fav_find(const char *path) {
    for (int i = 0; i < fav_count; i++) if (!strcmp(favs[i], path)) return i;
    return -1;
}
static void fav_load(void) {
    fav_count = 0;
    if (!M.fs_ok) return;
    static char buf[APPS_MAX * 98];
    int n = fs_read("/config/favorites.txt", 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    for (char *p = buf; *p && fav_count < APPS_MAX; ) {
        while (*p == '\r' || *p == '\n') p++;
        if (!*p) break;
        char *s = p;
        while (*p && *p != '\r' && *p != '\n') p++;
        if (*p) *p++ = 0;
        if (*s) { snprintf(favs[fav_count], sizeof favs[0], "%s", s); fav_count++; }
    }
}
static void fav_save(void) {
    if (!M.fs_ok) return;
    static char buf[APPS_MAX * 98];
    uint32_t len = 0;
    for (int i = 0; i < fav_count; i++) {
        int r = snprintf(buf + len, sizeof buf - len, "%s\n", favs[i]);
        if (r > 0 && len + (uint32_t)r < sizeof buf) len += (uint32_t)r;
    }
    lfs_mkdir(&fs_lfs, "/config");
    fs_write("/config/favorites.txt", buf, len);
}
static int fav_toggle(const char *path) {
    int k = fav_find(path);
    if (k >= 0) {
        for (int i = k; i + 1 < fav_count; i++) strcpy(favs[i], favs[i + 1]);
        fav_count--;
        fav_save();
        return 0;
    }
    if (fav_count < APPS_MAX) {
        snprintf(favs[fav_count], sizeof favs[0], "%s", path);
        fav_count++;
        fav_save();
        return 1;
    }
    return 0;
}
static int nfc_opened, led_last = -1;
static void home_led(void);
static void nfc_leave(void);
static void diag_leave(void);

/* Which row has the focus is kept per screen: a screen built again (a setting changed) or returned to (B) shows
   the same row selected, not the first. */
static int focus_at[8], shown = -1;
static int focused_index(void) {
    lv_group_t *g = lv_group_get_default();
    lv_obj_t *f = lv_group_get_focused(g);
    for (uint32_t i = 0; f && i < lv_group_get_obj_count(g); i++) if (lv_group_get_obj_by_index(g, i) == f) return (int)i;
    return 0;
}
static void status_text(void);
static lv_obj_t *bright_row, *diag_info_lbl;       /* (Settings' Brightness row / Hardware Test status) */
static lv_obj_t *pcu_title, *pcu_sub, *pcu_spin, *pcu_ico, *pcu_bar, *pcu_detail, *pcu_btn;
static lv_obj_t *pcw_title, *pcw_sub, *pcw_spin;
static uint32_t pcu_seq, pcu_done_ms;
static dbg_upd_phase_t pcu_phase;
static int pcu_countdown_sec, pcu_led_on, pcu_sound_pending;
static int quiet;                                  /* (focus set by the menu itself: no click) */
static int going;                                  /* how the next show() comes in: 1 on, -1 back, 0 at once (rebuilt) */
static void show(void) {                           /* build stack[depth] again and switch to it */
    quiet = 1;
    lv_group_t *g = lv_group_get_default();
    lv_obj_t *scr = lv_obj_create(NULL);
    if (shown >= 0 && shown <= depth) focus_at[shown] = focused_index();     /* (a screen left by B forgets its row) */
    lv_group_remove_all_objs(g);
    status = pc_ico = battery = batt_lbl = clk = 0;
    bright_row = NULL;
    pcu_title = pcu_sub = pcu_spin = pcu_ico = pcu_bar = pcu_detail = pcu_btn = NULL;
    pcw_title = pcw_sub = pcw_spin = NULL;
    if (diag_info_lbl) { diag_leave(); diag_info_lbl = NULL; }
    if (nfc_opened && stack[depth] != nfc_screen) nfc_leave();
    { int need = stack[depth] == kb_screen || stack[depth] == diag_screen || stack[depth] == pc_upd_screen || stack[depth] == nfc_screen || stack[depth] == quick_screen;
      int want_dbg = 0;
      for (int k = 0; k <= depth; k++) { want_dbg |= (stack[k] == pc_wait_screen); }
      menu_dbg_temp(want_dbg);
      wup_lvgl_touch_enable(touch_active() || need); }
    stack[depth](scr);
    status_text();
    lv_obj_t *f = stack[depth] != kb_screen && focus_at[depth] < (int)lv_group_get_obj_count(g) ? lv_group_get_obj_by_index(g, (uint32_t)focus_at[depth]) : 0;
    if (!f && lv_group_get_obj_count(g)) f = lv_group_get_obj_by_index(g, 0);
    if (f && stack[depth] != kb_screen) { lv_group_focus_obj(f); lv_obj_add_state(f, LV_STATE_FOCUS_KEY); }   /* shown selected, as after a button press */
    shown = depth;
    quiet = 0;
#ifdef WUP_EMU_TOUCH
    going = 0;                                             /* (emulator: instant screen switches without slow software fades) */
#endif
    wup_lvgl_load(scr, lv_obj_get_child(scr, 1), going);   /* (fading in, its content sliding in: going on or back) */
    going = 0;
}
/* How screens come in: home's places (Settings, the App Store, Stream, the Netloader, the remote) fade in where they
   are, and fade back to home; the pages within a place slide in from the right, and back from the left */
static void push(screen_fn f) { if (depth < 7) { sound_click(); ui_haptic(); stack[++depth] = f; focus_at[depth] = 0; going = depth == 1 ? 2 : 1; show(); } }
static void pop(void) { if (depth > 0) { sound_click(); ui_haptic(); depth--; going = depth == 0 ? 2 : -1; show(); } }
static void on_group_focus(lv_group_t *g) {
    if (!quiet) sound_click();
    lv_obj_t *f = lv_group_get_focused(g);          /* the last row that can be selected: the list shows its end too */
    uint32_t n = lv_group_get_obj_count(g);         /* (rows below it that only show something, like Storage) */
    if (f && n && lv_group_get_obj_by_index(g, n - 1) == f) lv_obj_scroll_to_y(lv_obj_get_parent(f), LV_COORD_MAX, quiet ? LV_ANIM_OFF : LV_ANIM_ON);
}
static void defer(void (*f)(void)) { deferred = f; }
/* Slow work (the network, the flash, a key derived from a password) on a thread of its own, below the screen's in
   priority (now above: see job_start): the screen goes on drawing while it runs, and a spinner keeps turning (it stalled whenever the work ran
   here, between the few times it let the screen draw). While a job runs the screen is drawn about 30 times a second
   and sleeps in between (main.c), so the work has most of the time: a secure connection's setup is quick enough that
   the server waits for it (2.3.3 drew as often as it could, and Software Update's server gave up). The work touches
   nothing of LVGL's; while it runs the menu takes no buttons (but for a quiet one), and its own use of the storage and
   the network pauses (ui_busy: menu_poll, the autojoin). Then `after` runs here, on the screen's thread. A bar's
   progress comes back through job_pct. */
static void (*job_work)(void), (*job_after)(void), (*next_work)(void), (*next_after)(void);
static volatile int job_state, job_pct = -1;      /* job_state: 0 none, 1 working, 2 done */
static int job_quiet, next_quiet, job_thr = -1;    /* quiet: the buttons go on working (the look for updates at start) */
int ui_busy(void) { return job_state != 0; }
int ui_asleep(void) { return screen_asleep != 0; }
static void job_entry(void *a) { (void)a; job_work(); job_state = 2; }
static void job_start(void (*work)(void), void (*after)(void), int quiet) {
    if (job_state) { next_work = work; next_after = after; next_quiet = quiet; return; }   /* (after the one running) */
    job_work = work; job_after = after; job_quiet = quiet; job_pct = -1; job_state = 1;
    /* (128 KB: a secure connection needs much of it. Above the screen's thread: it sleeps while it waits (the network,
       the flash), and the screen draws then; below it, a frame being drawn kept it from the flash past the driver's
       100 ms for a write, which counts as time-out: "the files couldn't be written") */
    int h = wup_thread_start(job_entry, 0, 128 * 1024, 1);
    if (h < 0) { job_thr = -1; work(); job_state = 2; } else job_thr = h;
}
static void bg(void (*work)(void), void (*after)(void)) { job_start(work, after, 0); }
static void job_finish(void) {                     /* (the screen's thread: a job has ended) */
    if (job_thr >= 0) { wup_thread_join(job_thr, 500); job_thr = -1; }   /* (reclaim the 128 KB stack before job_after allocates icons) */
    job_state = 0;
    if (job_after) job_after();
    if (next_work) { void (*w)(void) = next_work, (*a)(void) = next_after; int q = next_quiet; next_work = 0; job_start(w, a, q); }
}
static void job_wait(void) {                       /* (a quiet one, before something that uses the network or starts an app) */
    while (job_state || next_work) { if (job_state == 2) job_finish(); else wup_sleep(10); }
}

/* ---- the parts of a screen */
#define HUD 20                                     /* the size of everything in the bars: button badges, Wi-Fi, battery */
#define TITLE_H 64                                 /* the title bar's height */
#define HINTS_H 44                                 /* the hint bar's */
static unsigned hint_pressed;
static void on_hint_click(lv_event_t *e) {
    unsigned bit = (unsigned)(uintptr_t)lv_event_get_user_data(e);
    if (bit == WUP_A) {
        lv_obj_t *f = lv_group_get_focused(lv_group_get_default());
        if (f) { sound_click(); ui_haptic(); lv_obj_send_event(f, LV_EVENT_CLICKED, NULL); return; }
    }
    hint_pressed |= bit;
}
/* the hints at the bottom right: "B Back    A Select" -> for each, the button as a round badge, then what it does */
static void hint_bar(lv_obj_t *scr, const char *hints) {
    lv_color_t ink = M.cfg.light ? lv_color_hex(0x202124) : lv_color_hex(0xf2f2f2), paper = M.cfg.light ? lv_color_white() : lv_color_hex(0x15171a);
    lv_obj_t *bar = lv_obj_create(scr);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, LV_PCT(100), HINTS_H); lv_obj_set_style_pad_hor(bar, 32, 0); lv_obj_set_style_pad_column(bar, 6, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (!depth) {                                   /* home: the menu's version at the left */
        lv_obj_t *v = lv_label_create(bar);
        lv_label_set_text(v, "v" MENU_VERSION); lv_obj_set_style_text_font(v, &inter_16, 0); lv_obj_set_style_text_opa(v, LV_OPA_50, 0);
        lv_obj_set_flex_grow(v, 1);
    }
    int clickable = touch_active();
    for (const char *p = hints; *p; ) {
        char key[3] = { *p, 0, 0 }, what[32]; int n = 0;
        if (p[0] == 'Z' && (p[1] == 'L' || p[1] == 'R')) { key[1] = p[1]; p += 2; }
        else p++;
        while (*p == ' ') p++;
        while (*p && !(p[0] == ' ' && p[1] == ' ') && n < 31) what[n++] = *p++;
        what[n] = 0; while (*p == ' ') p++;
        lv_obj_t *host = bar;
        if (clickable) {
            lv_obj_t *item = lv_obj_create(bar);
            lv_obj_remove_style_all(item);
            lv_obj_set_size(item, LV_SIZE_CONTENT, HINTS_H);
            lv_obj_set_style_pad_column(item, 6, 0); lv_obj_set_style_pad_right(item, 14, 0);
            lv_obj_set_flex_flow(item, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(item, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_add_flag(item, LV_OBJ_FLAG_CLICKABLE);
            unsigned bit = (key[0] == 'Z' && key[1] == 'L') ? WUP_ZL :
                           (key[0] == 'Z' && key[1] == 'R') ? WUP_ZR :
                           key[0] == 'B' ? WUP_B : key[0] == 'X' ? WUP_X : key[0] == 'Y' ? WUP_Y :
                           key[0] == '+' ? WUP_PLUS : key[0] == '-' ? WUP_MINUS : key[0] == 'A' ? WUP_A :
                           key[0] == 'L' ? WUP_L : key[0] == 'R' ? WUP_R :
                           key[0] == 'H' ? WUP_HOME : 0;
            if (bit) lv_obj_add_event_cb(item, on_hint_click, LV_EVENT_CLICKED, (void *)(uintptr_t)bit);
            host = item;
        }
        lv_obj_t *badge = lv_obj_create(host);
        lv_obj_remove_style_all(badge);
        lv_obj_remove_flag(badge, LV_OBJ_FLAG_CLICKABLE);
        if (key[1]) {
            lv_obj_set_size(badge, HUD + 10, HUD); lv_obj_set_style_radius(badge, 10, 0);
        } else {
            lv_obj_set_size(badge, HUD, HUD); lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
        }
        lv_obj_set_style_bg_color(badge, ink, 0); lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
        if (key[0] == '+' || key[0] == '-') {        /* (drawn, not a glyph: the font's sit low, and small) */
            for (int v = 0; v < (key[0] == '+' ? 2 : 1); v++) {
                lv_obj_t *r = lv_obj_create(badge);
                lv_obj_remove_style_all(r);
                lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE);
                lv_obj_set_size(r, v ? 2 : 10, v ? 10 : 2); lv_obj_set_style_radius(r, 1, 0);
                lv_obj_set_style_bg_color(r, paper, 0); lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0); lv_obj_center(r);
            }
        } else {
            lv_obj_t *k = lv_label_create(badge);
            lv_label_set_text(k, key); lv_obj_set_style_text_font(k, (key[0] == 'H' || key[1]) ? &inter_16 : &inter_hud, 0); lv_obj_set_style_text_color(k, paper, 0); lv_obj_align(k, LV_ALIGN_CENTER, 0, 0);
        }
        lv_obj_t *t = lv_label_create(host);
        lv_label_set_text(t, what); lv_obj_set_style_text_font(t, &inter_16, 0); lv_obj_set_style_text_opa(t, LV_OPA_70, 0);
        if (!clickable) lv_obj_set_style_pad_right(t, 14, 0);
    }
}
/* the menu's mark beside its name at home: a rounded tile in the Wii U's blue with a U cut through it (our own drawing,
   in the spirit of the console's; made once, its edges smoothed, the cut showing the bar's colour) */
#define MARK_W 38
#define MARK_H 28                                   /* (the name's capitals are 24 pixels: 2 more above and below, as a
                                                       rounded shape looks smaller than its height) */
static const void *mark(void) {
    static uint8_t px[MARK_W * MARK_H * 3];
    static lv_image_dsc_t d;
    if (d.data) return &d;
    const float rad = 6.0f, cx = MARK_W / 2.0f, r = 6.8f, s = 2.1f, yc = 12.0f;    /* the tile's corners; the U: its
                                                                                        bend's radius, half its stroke */
    uint16_t blue = (uint16_t)((0x00 >> 3) << 11 | (0x96 >> 2) << 5 | 0xc8 >> 3);   /* #0096C8 */
    for (int y = 0; y < MARK_H; y++) for (int x = 0; x < MARK_W; x++) {
        int in = 0;
        for (int sy = 0; sy < 4; sy++) for (int sx = 0; sx < 4; sx++) {   /* (4 x 4 samples a pixel: smooth edges) */
            float fx = x + (sx + 0.5f) / 4, fy = y + (sy + 0.5f) / 4;
            float qx = fx < rad ? rad : fx > MARK_W - rad ? MARK_W - rad : fx, qy = fy < rad ? rad : fy > MARK_H - rad ? MARK_H - rad : fy;
            if ((fx - qx) * (fx - qx) + (fy - qy) * (fy - qy) > rad * rad) continue;   /* outside the tile */
            float dx = fx - cx, dy = fy - yc, u;
            if (fy <= yc) u = (dx < 0 ? -dx : dx) - r;                     /* the U's sides, open at the top */
            else u = __builtin_sqrtf(dx * dx + dy * dy) - r;               /* its bend */
            if ((u < 0 ? -u : u) <= s) continue;                           /* in the U: cut */
            in++;
        }
        ((uint16_t *)px)[y * MARK_W + x] = blue;
        px[MARK_W * MARK_H * 2 + y * MARK_W + x] = (uint8_t)(in * 255 / 16);
    }
    d.header.magic = LV_IMAGE_HEADER_MAGIC; d.header.cf = LV_COLOR_FORMAT_RGB565A8;
    d.header.w = MARK_W; d.header.h = MARK_H; d.header.stride = MARK_W * 2;
    d.data = px; d.data_size = sizeof px;
    return &d;
}
/* Wi-Fi, charging and the battery, on every screen, at the size of the button badges: -> the row holding them */
static lv_obj_t *status_box(lv_obj_t *bar) {
    lv_color_t ink = M.cfg.light ? lv_color_hex(0x202124) : lv_color_hex(0xf2f2f2);
    lv_obj_t *st = lv_obj_create(bar);
    lv_obj_remove_style_all(st); lv_obj_set_size(st, LV_SIZE_CONTENT, 28); lv_obj_set_style_pad_column(st, 10, 0);
    lv_obj_remove_flag(st, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(st, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(st, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    pc_ico = lv_label_create(st); lv_label_set_text(pc_ico, WUP_SYMBOL_TERMINAL);
    lv_obj_set_style_text_color(pc_ico, accent_color(), 0);
    lv_obj_add_flag(pc_ico, LV_OBJ_FLAG_HIDDEN);
    status = lv_label_create(st); lv_label_set_text(status, ""); lv_obj_set_style_text_color(status, ink, 0);
    lv_obj_t *bat = lv_obj_create(st);            /* the battery: a body with its charge inside, and the tip */
    lv_obj_remove_style_all(bat); lv_obj_set_size(bat, 36, HUD - 4);
    lv_obj_t *body = lv_obj_create(bat);
    lv_obj_remove_style_all(body); lv_obj_set_size(body, 32, HUD - 4); lv_obj_set_style_radius(body, 4, 0);
    lv_obj_set_style_border_width(body, 2, 0); lv_obj_set_style_border_color(body, ink, 0); lv_obj_set_style_pad_all(body, 2, 0);
    battery = lv_obj_create(body);
    lv_obj_remove_style_all(battery); lv_obj_set_height(battery, LV_PCT(100)); lv_obj_set_style_radius(battery, 1, 0);
    lv_obj_set_style_bg_color(battery, ink, 0); lv_obj_set_style_bg_opa(battery, LV_OPA_COVER, 0);
    lv_obj_t *tip = lv_obj_create(bat);
    lv_obj_remove_style_all(tip); lv_obj_set_size(tip, 3, 7); lv_obj_align(tip, LV_ALIGN_RIGHT_MID, 0, 0); lv_obj_set_style_radius(tip, 1, 0);
    lv_obj_set_style_bg_color(tip, ink, 0); lv_obj_set_style_bg_opa(tip, LV_OPA_COVER, 0);
    batt_lbl = lv_label_create(st); lv_label_set_text(batt_lbl, ""); lv_obj_set_style_text_font(batt_lbl, &inter_16, 0);
    lv_obj_set_style_text_color(batt_lbl, ink, 0); lv_obj_set_style_text_opa(batt_lbl, LV_OPA_80, 0);
    clk = lv_label_create(st); lv_label_set_text(clk, ""); lv_obj_set_style_text_color(clk, ink, 0);   /* the time, once known */
    return st;
}
static lv_obj_t *page(lv_obj_t *scr, const char *title, const char *hints) {
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 0, 0); lv_obj_set_style_pad_row(scr, 0, 0);
    lv_obj_t *bar = lv_obj_create(scr);
    lv_obj_remove_style_all(bar);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);         /* (a title bar never scrolls: it was draggable by its clock) */
    lv_obj_set_size(bar, LV_PCT(100), TITLE_H); lv_obj_set_style_pad_hor(bar, 32, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *head = bar;
    if (!depth) {                                   /* home: the mark, then the name */
        head = lv_obj_create(bar);
        lv_obj_remove_style_all(head); lv_obj_remove_flag(head, LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_size(head, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(head, 12, 0);
        lv_obj_t *m = lv_image_create(head); lv_image_set_src(m, mark());
        lv_obj_set_style_translate_y(m, 0, 0);       /* (half a pixel below the capitals' middle: it looks centred so) */
    }
    lv_obj_t *t = lv_label_create(head);
    lv_label_set_text(t, title); lv_obj_set_style_text_font(t, &inter_32, 0);
    status_box(bar);
    lv_obj_t *list = lv_list_create(scr);
    lv_obj_set_width(list, LV_PCT(100)); lv_obj_set_flex_grow(list, 1);
    lv_obj_set_style_radius(list, 0, 0); lv_obj_set_style_border_width(list, 0, 0); lv_obj_set_style_pad_hor(list, 24, 0);
    /* One fill under the list instead of three: the theme filled the screen (grey), the list (white) and every row
       (white) on each frame of a scroll, and filling was two thirds of the time. Now the screen has the list's colour,
       the list and its rows nothing (a row only when selected or pressed: row), and the two bars the screen's grey */
    lv_color_t back = lv_obj_get_style_bg_color(scr, 0), card = lv_obj_get_style_bg_color(list, 0);
    lv_obj_set_style_bg_color(scr, card, 0);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(bar, back, 0); lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    hint_bar(scr, hints);
    lv_obj_t *hb = lv_obj_get_child(scr, -1);
    lv_obj_set_style_bg_color(hb, back, 0); lv_obj_set_style_bg_opa(hb, LV_OPA_COVER, 0);
    return list;
}
/* a touch screen's bar (the TV remote, remote.c): the title bar as page() makes it, with slots for touch controls:
   left (before the title), after (after it), right (after the status). -> the area below, the whole rest of the
   screen in the list's colour (no hint bar: nothing on these screens is for the buttons) */
lv_obj_t *ui_bar(lv_obj_t *scr, const char *title, lv_obj_t **left, lv_obj_t **after, lv_obj_t **right) {
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(scr, 0, 0); lv_obj_set_style_pad_row(scr, 0, 0);
    lv_color_t back = lv_obj_get_style_bg_color(scr, 0);
    lv_obj_t *bar = lv_obj_create(scr);
    lv_obj_remove_style_all(bar);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);         /* (a title bar never scrolls: it was draggable by its clock) */
    lv_obj_set_size(bar, LV_PCT(100), TITLE_H);
    lv_obj_set_style_pad_left(bar, left ? 20 : 32, 0); lv_obj_set_style_pad_right(bar, right ? 20 : 32, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_color(bar, back, 0); lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_t *head = lv_obj_create(bar);
    lv_obj_remove_style_all(head); lv_obj_remove_flag(head, LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_size(head, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(head, 14, 0);
    lv_obj_t *slot;
    if (left) { slot = *left = lv_obj_create(head); lv_obj_remove_style_all(slot); lv_obj_set_size(slot, LV_SIZE_CONTENT, LV_SIZE_CONTENT); }
    lv_obj_t *t = lv_label_create(head);
    lv_label_set_text(t, title); lv_obj_set_style_text_font(t, &inter_32, 0);
    if (after) { slot = *after = lv_obj_create(head); lv_obj_remove_style_all(slot); lv_obj_set_size(slot, LV_SIZE_CONTENT, LV_SIZE_CONTENT); }
    lv_obj_t *st = status_box(bar);
    if (right) {
        lv_obj_set_height(st, 44);                   /* (room for a round button: 28 cut off its top and bottom) */
        slot = *right = lv_obj_create(st); lv_obj_remove_style_all(slot); lv_obj_set_size(slot, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(slot, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(slot, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(slot, 10, 0); lv_obj_set_style_pad_left(slot, 8, 0);
    }
    lv_obj_t *area = lv_obj_create(scr);
    lv_color_t card = lv_obj_get_style_bg_color(area, 0);     /* (the theme's card: the colour lists have) */
    lv_obj_remove_style_all(area);
    lv_obj_set_width(area, LV_PCT(100)); lv_obj_set_flex_grow(area, 1); lv_obj_remove_flag(area, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(area, card, 0); lv_obj_set_style_bg_opa(area, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(scr, card, 0);
    return area;
}
void ui_push(ui_screen_fn f) { push(f); }
void ui_pop(void) { pop(); }
void ui_home(void) { if (depth) { sound_click(); ui_haptic(); depth = 0; going = 2; show(); } }
void ui_defer(void (*f)(void)) { defer(f); }
ui_screen_fn ui_top(void) { return stack[depth]; }
/* a page's list holding one thing in the middle (a wait, an empty home): in the middle of the screen, not of the list.
   The title bar is taller than the hint bar, so the list's middle is (TITLE_H - HINTS_H) / 2 below the screen's */
static void centred(lv_obj_t *list) {
    lv_obj_set_flex_align(list, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_bottom(list, lv_obj_get_style_pad_top(list, 0) + TITLE_H - HINTS_H, 0);
}
static lv_obj_t *row(lv_obj_t *list, const void *icon, const char *text, const char *value, lv_event_cb_t cb, void *arg) {
    lv_obj_t *b = lv_list_add_button(list, icon, text);
    lv_obj_set_style_pad_ver(b, 16, 0);
    wup_lvgl_row(b);                               /* (selected: a rounded pill) */
    /* (filled only when selected or pressed: the screen's colour is the list's, page) */
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_FOCUSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    if (icon && lv_image_src_get_type(icon) == LV_IMAGE_SRC_SYMBOL) {       /* symbols differ in width: one column, so the texts line up */
        lv_obj_t *im = lv_obj_get_child(b, 0);
        lv_obj_set_width(im, 28); lv_image_set_inner_align(im, LV_IMAGE_ALIGN_CENTER);
    }
    if (value) { lv_obj_t *v = lv_label_create(b); lv_label_set_text(v, value); lv_obj_set_style_text_opa(v, LV_OPA_60, 0); }
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, arg); else { lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE); lv_group_remove_obj(b); }
    return b;
}
/* App list row: 64x64 icon on the left, static title (20px) + wrapped multi-line description (16px) in a column
   (avoids lv_list_add_button's default LV_LABEL_LONG_SCROLL_CIRCULAR scrolling every row simultaneously). */
static lv_obj_t *app_row(lv_obj_t *list, const void *icon, const char *title, const char *desc, const char *value, lv_event_cb_t cb, void *arg) {
    lv_obj_t *b = lv_list_add_button(list, icon, NULL);
    lv_obj_set_style_pad_ver(b, 14, 0);
    lv_obj_set_style_pad_column(b, 14, 0);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    wup_lvgl_row(b);                               /* (selected: a rounded pill) */
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_FOCUSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    if (icon && lv_image_src_get_type(icon) == LV_IMAGE_SRC_SYMBOL) {
        lv_obj_t *im = lv_obj_get_child(b, 0);
        lv_obj_set_width(im, 64); lv_image_set_inner_align(im, LV_IMAGE_ALIGN_CENTER);
    }
    lv_obj_t *col = lv_obj_create(b);
    lv_obj_remove_style_all(col);
    lv_obj_remove_flag(col, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(col, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(col, 4, 0);
    lv_obj_t *tl = lv_label_create(col);
    lv_label_set_text(tl, title);
    lv_obj_set_width(tl, LV_PCT(100));
    lv_label_set_long_mode(tl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(tl, &inter_20, 0);
    if (desc && desc[0]) {
        lv_obj_t *dl = lv_label_create(col);
        lv_label_set_text(dl, desc);
        lv_obj_set_width(dl, LV_PCT(100));
        lv_label_set_long_mode(dl, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(dl, &inter_16, 0);
        lv_obj_set_style_text_opa(dl, LV_OPA_70, 0);
        lv_obj_set_style_text_line_space(dl, 2, 0);
    }
    if (value && value[0]) { lv_obj_t *v = lv_label_create(b); lv_label_set_text(v, value); lv_obj_set_style_text_opa(v, LV_OPA_60, 0); }
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, arg); else { lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE); lv_group_remove_obj(b); }
    return b;
}
static void sw_row_icon(lv_obj_t *list, const void *icon, const char *text, int on, lv_event_cb_t cb) {
    lv_obj_t *b = row(list, icon, text, NULL, cb, NULL), *s = lv_switch_create(b);
    lv_group_remove_obj(s); lv_obj_remove_flag(s, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s, 46, 24);                     /* (no taller than the text: every row the same height) */
    lv_obj_set_style_bg_color(s, lv_palette_main(LV_PALETTE_GREEN), LV_PART_INDICATOR | LV_STATE_CHECKED);   /* (blue is the selected row's)*/
    if (on) lv_obj_add_state(s, LV_STATE_CHECKED);
}
static void sw_row(lv_obj_t *list, const char *text, int on, lv_event_cb_t cb) { sw_row_icon(list, NULL, text, on, cb); }
static void note(lv_obj_t *list, const char *text) {
    lv_obj_t *l = lv_label_create(list);
    lv_label_set_text(l, text); lv_obj_set_width(l, LV_PCT(100)); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(l, &inter_16, 0); lv_obj_set_style_text_opa(l, LV_OPA_60, 0);
    lv_obj_set_style_pad_hor(l, 16, 0); lv_obj_set_style_pad_top(l, 8, 0); lv_obj_set_style_pad_bottom(l, 20, 0);
}
static void apply_theme(void) {
    lv_display_t *d = lv_display_get_default();
    lv_display_set_theme(d, lv_theme_default_init(d, accent_color(), lv_palette_main(LV_PALETTE_RED), !M.cfg.light, &inter_20));
}

/* ---- a keyboard: a Wi-Fi password, a hidden network's name, the file sharing password */
static char kb_title[64], kb_text[160];
static const char *kb_hint = "Password"; static int kb_min = 8, kb_max = 63, kb_or_empty;
static void (*kb_done)(void);
static void kb_event(lv_event_t *e) {
    lv_obj_t *ta = lv_event_get_user_data(e);
    if (lv_event_get_code(e) == LV_EVENT_READY) {
        const char *t = lv_textarea_get_text(ta);
        if ((int)strlen(t) < kb_min && !(kb_or_empty && !t[0])) return;   /* (a WPA2 password: 8 or more) */
        strncpy(kb_text, t, sizeof kb_text - 1); kb_text[sizeof kb_text - 1] = 0;
        defer(kb_done);
    } else if (!lv_event_get_param(e)) defer(pop); /* the keyboard's own "put away" key. (B, which LVGL also reports as a
                                                      cancel, is kb_buttons': it deletes, or with nothing typed goes back) */
}
/* The GamePad's buttons type too, as on other consoles' keyboards: B deletes (with nothing typed: back), Y a space, X
   capitals, - symbols, + done, L and R move through the text. Each of those keys carries its button, small, in its
   corner (drawn as the key is: the keyboard has no place for children on its keys). */
static lv_obj_t *kb_ta;
static const char *kb_button(const char *key) {
    static const struct { const char *key, *button; } of[] = { { LV_SYMBOL_BACKSPACE, "B" }, { " ", "Y" }, { "ABC", "X" }, { "abc", "X" }, { "1#", "-" },
                                                               { LV_SYMBOL_OK, "+" }, { LV_SYMBOL_LEFT, "L" }, { LV_SYMBOL_RIGHT, "R" } };
    for (unsigned i = 0; key && i < sizeof of / sizeof of[0]; i++) if (!strcmp(key, of[i].key)) return of[i].button;
    return NULL;
}
static void kb_draw(lv_event_t *e) {
    lv_draw_task_t *t = lv_event_get_draw_task(e);
    lv_draw_dsc_base_t *base = lv_draw_task_get_draw_dsc(t);
    if (!base || base->part != LV_PART_ITEMS || lv_draw_task_get_type(t) != LV_DRAW_TASK_TYPE_FILL) return;
    const char *b = kb_button(lv_buttonmatrix_get_button_text(lv_event_get_target(e), base->id1));
    if (!b) return;
    lv_area_t a, at; lv_draw_task_get_area(t, &a);
    at.x1 = a.x1 + 5; at.y1 = a.y1 + 5; at.x2 = at.x1 + 17; at.y2 = at.y1 + 17;
    lv_draw_rect_dsc_t r; lv_draw_rect_dsc_init(&r);
    r.bg_color = M.cfg.light ? lv_color_hex(0x202124) : lv_color_hex(0xf2f2f2); r.bg_opa = LV_OPA_70; r.radius = LV_RADIUS_CIRCLE;
    lv_draw_rect(base->layer, &r, &at);
    lv_draw_label_dsc_t l; lv_draw_label_dsc_init(&l);
    l.font = &inter_hud; l.color = M.cfg.light ? lv_color_white() : lv_color_hex(0x15171a); l.text = b; l.align = LV_TEXT_ALIGN_CENTER;
    at.y1 += (18 - lv_font_get_line_height(&inter_hud)) / 2;
    lv_draw_label(base->layer, &l, &at);
}
static void kb_buttons(unsigned pressed, unsigned *left) {   /* the buttons that type; *left: what is for the rest of the menu */
    lv_obj_t *kb = kb_obj, *ta = kb_ta;
    *left = pressed & ~(WUP_B | WUP_Y | WUP_X | WUP_MINUS | WUP_PLUS | WUP_L | WUP_R);
    if (pressed & (WUP_B | WUP_Y | WUP_X | WUP_MINUS | WUP_PLUS | WUP_L | WUP_R)) sound_click();
    if (pressed & WUP_B) { if (lv_textarea_get_text(ta)[0]) lv_textarea_delete_char(ta); else *left |= WUP_B; }   /* (nothing typed: back) */
    if (pressed & WUP_Y) lv_textarea_add_char(ta, ' ');
    if (pressed & WUP_L) lv_textarea_cursor_left(ta);
    if (pressed & WUP_R) lv_textarea_cursor_right(ta);
    if (pressed & (WUP_X | WUP_MINUS)) {
        lv_keyboard_mode_t m = lv_keyboard_get_mode(kb), to;
        if (pressed & WUP_X) to = m == LV_KEYBOARD_MODE_TEXT_LOWER ? LV_KEYBOARD_MODE_TEXT_UPPER : LV_KEYBOARD_MODE_TEXT_LOWER;
        else to = m == LV_KEYBOARD_MODE_SPECIAL ? LV_KEYBOARD_MODE_TEXT_LOWER : LV_KEYBOARD_MODE_SPECIAL;
        uint32_t sel = lv_buttonmatrix_get_selected_button(kb);
        lv_keyboard_set_mode(kb, to);
        lv_buttonmatrix_set_selected_button(kb, sel == LV_BUTTONMATRIX_BUTTON_NONE ? 0 : sel);     /* (the selection stays where it was) */
    }
    if (pressed & WUP_PLUS) lv_obj_send_event(kb, LV_EVENT_READY, NULL);
}
static void kb_key(lv_event_t *e) {                 /* a click for every move (held: every repeat) and key typed */
    uint32_t k = lv_event_get_key(e);
    if (k == LV_KEY_UP || k == LV_KEY_DOWN || k == LV_KEY_LEFT || k == LV_KEY_RIGHT || k == LV_KEY_ENTER) sound_click();
}
static int kb_tapped, kb_typed;                    /* a key was touched (its click is made); a character came in */
static void kb_press(lv_event_t *e) {               /* the stylus: a click for every key, the one selected already too */
    lv_indev_t *in = lv_event_get_indev(e);
    if (!in || lv_indev_get_type(in) != LV_INDEV_TYPE_POINTER) return;
    if (lv_buttonmatrix_get_selected_button(lv_event_get_target(e)) == LV_BUTTONMATRIX_BUTTON_NONE) return;
    sound_click(); kb_tapped = 1;
}
static void kb_insert(lv_event_t *e) { (void)e; kb_typed = 1; }
static void kb_unshift(void) {                      /* capitals are for one character: then small letters again */
    if (lv_keyboard_get_mode(kb_obj) != LV_KEYBOARD_MODE_TEXT_UPPER) return;
    uint32_t sel = lv_buttonmatrix_get_selected_button(kb_obj);
    lv_keyboard_set_mode(kb_obj, LV_KEYBOARD_MODE_TEXT_LOWER);
    if (sel != LV_BUTTONMATRIX_BUTTON_NONE) lv_buttonmatrix_set_selected_button(kb_obj, sel);   /* (the selection stays where it was) */
}
#define KB_BTN(w) (LV_BUTTONMATRIX_CTRL_POPOVER | (w))
#define KB_CTRL_SPEC (LV_KEYBOARD_CTRL_BUTTON_FLAGS)
static const char *const kb_azerty_lc[] = {
    "1#", "a", "z", "e", "r", "t", "y", "u", "i", "o", "p", LV_SYMBOL_BACKSPACE, "\n",
    "ABC", "q", "s", "d", "f", "g", "h", "j", "k", "l", "m", LV_SYMBOL_NEW_LINE, "\n",
    "_", "-", "w", "x", "c", "v", "b", "n", ".", ",", ":", "\n",
    LV_SYMBOL_KEYBOARD, LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""
};
static const char *const kb_azerty_uc[] = {
    "1#", "A", "Z", "E", "R", "T", "Y", "U", "I", "O", "P", LV_SYMBOL_BACKSPACE, "\n",
    "abc", "Q", "S", "D", "F", "G", "H", "J", "K", "L", "M", LV_SYMBOL_NEW_LINE, "\n",
    "_", "-", "W", "X", "C", "V", "B", "N", ".", ",", ":", "\n",
    LV_SYMBOL_CLOSE, LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""
};
static const lv_buttonmatrix_ctrl_t kb_azerty_ctrl[] = {
    KB_CTRL_SPEC | 5, KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), LV_BUTTONMATRIX_CTRL_CHECKED | 7,
    KB_CTRL_SPEC | 5, KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), LV_BUTTONMATRIX_CTRL_CHECKED | 7,
    LV_BUTTONMATRIX_CTRL_CHECKED | KB_BTN(1), LV_BUTTONMATRIX_CTRL_CHECKED | KB_BTN(1), KB_BTN(1), KB_BTN(1), KB_BTN(1), KB_BTN(1), KB_BTN(1), KB_BTN(1), LV_BUTTONMATRIX_CTRL_CHECKED | KB_BTN(1), LV_BUTTONMATRIX_CTRL_CHECKED | KB_BTN(1), LV_BUTTONMATRIX_CTRL_CHECKED | KB_BTN(1),
    KB_CTRL_SPEC | 2, LV_BUTTONMATRIX_CTRL_CHECKED | 2, 6, LV_BUTTONMATRIX_CTRL_CHECKED | 2, KB_CTRL_SPEC | 2
};
static const char *const kb_qwerty_lc[] = {
    "1#", "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", LV_SYMBOL_BACKSPACE, "\n",
    "ABC", "a", "s", "d", "f", "g", "h", "j", "k", "l", LV_SYMBOL_NEW_LINE, "\n",
    "_", "-", "z", "x", "c", "v", "b", "n", "m", ".", ",", ":", "\n",
    LV_SYMBOL_KEYBOARD, LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""
};
static const char *const kb_qwerty_uc[] = {
    "1#", "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", LV_SYMBOL_BACKSPACE, "\n",
    "abc", "A", "S", "D", "F", "G", "H", "J", "K", "L", LV_SYMBOL_NEW_LINE, "\n",
    "_", "-", "Z", "X", "C", "V", "B", "N", "M", ".", ",", ":", "\n",
    LV_SYMBOL_CLOSE, LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""
};
static const lv_buttonmatrix_ctrl_t kb_qwerty_ctrl[] = {
    KB_CTRL_SPEC | 5, KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), KB_BTN(4), LV_BUTTONMATRIX_CTRL_CHECKED | 7,
    KB_CTRL_SPEC | 6, KB_BTN(3), KB_BTN(3), KB_BTN(3), KB_BTN(3), KB_BTN(3), KB_BTN(3), KB_BTN(3), KB_BTN(3), KB_BTN(3), LV_BUTTONMATRIX_CTRL_CHECKED | 7,
    LV_BUTTONMATRIX_CTRL_CHECKED | KB_BTN(1), LV_BUTTONMATRIX_CTRL_CHECKED | KB_BTN(1), KB_BTN(1), KB_BTN(1), KB_BTN(1), KB_BTN(1), KB_BTN(1), KB_BTN(1), KB_BTN(1), LV_BUTTONMATRIX_CTRL_CHECKED | KB_BTN(1), LV_BUTTONMATRIX_CTRL_CHECKED | KB_BTN(1), LV_BUTTONMATRIX_CTRL_CHECKED | KB_BTN(1),
    KB_CTRL_SPEC | 2, LV_BUTTONMATRIX_CTRL_CHECKED | 2, 6, LV_BUTTONMATRIX_CTRL_CHECKED | 2, KB_CTRL_SPEC | 2
};
static void kb_screen(lv_obj_t *scr) {
    kb_tapped = kb_typed = 0;
    lv_obj_t *t = lv_label_create(scr);
    lv_label_set_text(t, kb_title); lv_obj_align(t, LV_ALIGN_TOP_LEFT, 32, 20);
    lv_obj_t *ta = kb_ta = lv_textarea_create(scr);
    lv_textarea_set_one_line(ta, true); lv_textarea_set_max_length(ta, (uint32_t)kb_max); lv_textarea_set_placeholder_text(ta, kb_hint);
    lv_obj_set_width(ta, 790); lv_obj_align(ta, LV_ALIGN_TOP_MID, 0, 60);
    lv_group_remove_obj(ta);
    lv_obj_t *kb = kb_obj = lv_keyboard_create(scr);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_LOWER, M.cfg.lang_fr ? kb_azerty_lc : kb_qwerty_lc, M.cfg.lang_fr ? kb_azerty_ctrl : kb_qwerty_ctrl);
    lv_keyboard_set_map(kb, LV_KEYBOARD_MODE_TEXT_UPPER, M.cfg.lang_fr ? kb_azerty_uc : kb_qwerty_uc, M.cfg.lang_fr ? kb_azerty_ctrl : kb_qwerty_ctrl);
    lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_TEXT_LOWER);
    lv_obj_set_size(kb, LV_PCT(100), 330);
    lv_keyboard_set_textarea(kb, ta);
    lv_obj_add_event_cb(kb, kb_event, LV_EVENT_READY, ta); lv_obj_add_event_cb(kb, kb_event, LV_EVENT_CANCEL, ta);
    lv_obj_set_style_outline_width(kb, 0, LV_STATE_FOCUS_KEY); lv_obj_set_style_border_width(kb, 0, LV_STATE_FOCUS_KEY);   /* (no focus line: it is all there is) */
    lv_obj_set_style_outline_width(kb, 0, LV_STATE_FOCUSED); lv_obj_set_style_border_width(kb, 0, 0);
    lv_obj_add_flag(kb, LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS); lv_obj_add_event_cb(kb, kb_draw, LV_EVENT_DRAW_TASK_ADDED, NULL);
    lv_obj_add_event_cb(kb, kb_key, LV_EVENT_KEY, NULL); lv_obj_add_event_cb(kb, kb_press, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(ta, kb_insert, LV_EVENT_INSERT, NULL);
    lv_group_focus_obj(kb);
    /* the text's cursor: a thin line, blinking, where the next letter goes. (The text box is not what the buttons move
       in, the keyboard is: it is given the state its cursor shows in, and the cursor its look, by hand) */
    lv_obj_add_state(ta, LV_STATE_FOCUSED);
    for (int st = 0; st < 2; st++) {
        lv_style_selector_t c = (lv_style_selector_t)LV_PART_CURSOR | (st ? LV_STATE_FOCUSED : 0);
        lv_obj_set_style_bg_opa(ta, LV_OPA_TRANSP, c);
        lv_obj_set_style_border_side(ta, LV_BORDER_SIDE_LEFT, c); lv_obj_set_style_border_width(ta, 2, c);
        lv_obj_set_style_border_color(ta, accent_color(), c); lv_obj_set_style_border_opa(ta, LV_OPA_COVER, c);
        lv_obj_set_style_anim_duration(ta, 530, c);        /* (on, off: about a second) */
    }
    lv_buttonmatrix_set_selected_button(kb, 1); lv_obj_add_state(kb, LV_STATE_FOCUS_KEY);   /* a key is selected from the start (the
                                                       keyboard only does that itself when a button press brought it up) */
}
static void ask_text(const char *title, const char *hint, int min, int max, int or_empty, void (*done)(void)) {
    snprintf(kb_title, sizeof kb_title, "%s", title); kb_done = done; memset(kb_text, 0, sizeof kb_text);
    kb_hint = hint; kb_min = min; kb_max = max; kb_or_empty = or_empty;
    if (stack[depth] == kb_screen) show(); else push(kb_screen);     /* (a second question: the keyboard again, empty) */
}
void ui_ask_text(const char *title, const char *hint, int min, int max, void (*done)(void)) { ask_text(title, hint, min, max, 0, done); }
const char *ui_text(void) { return kb_text; }
static void ask_password(const char *title, void (*done)(void)) { ask_text(title, TR("Password", "Mot de passe"), 8, 63, 0, done); }

/* the network's row: the network joined, or Not Connected */
static const char *net_label(void) {
#ifdef MENU_PREVIEW                                /* (pictures from the emulator, which has no Wi-Fi) */
    return "Home";
#endif
    if (M.ip[0]) return M.cfg.ssid;
    if (menu_connecting()) return TR("Connecting\xE2\x80\xA6", "Connexion\xE2\x80\xA6");
    return TR("Not Connected", "Non connecté");
}

/* ---- Wi-Fi */
#define MAXN 16
static wifi_net nets[MAXN];
static int nnets = -1, net_pick;                   /* -1: not searched yet, -2: no Wi-Fi. net_pick -1: other */
static wifi_net other;                             /* a network joined by its name: one that hides it */
static const char *fail_why;                       /* how the last try to join went wrong: said in an alert */
static void spinner(lv_obj_t *parent);
/* work in progress, the same everywhere (searching, joining, erasing): the spinner, a title ending in an ellipsis, and
   a quieter line under it, the whole in the middle of the screen. No line: none (hidden, so the spinner and title are
   what is centred; a caller that writes one later shows it). -> the title; *sub, *spin if wanted */
static lv_obj_t *busy(lv_obj_t *l, const char *title, const char *line, lv_obj_t **sub, lv_obj_t **spin) {
    centred(l);
    lv_obj_set_style_pad_row(l, 10, 0);
    spinner(l);
    lv_obj_t *sp = lv_obj_get_child(l, -1); lv_obj_set_style_margin_bottom(sp, 10, 0);
    lv_obj_t *t = lv_label_create(l); lv_obj_set_style_text_font(t, &inter_24, 0); lv_label_set_text(t, title);
    lv_obj_t *s = lv_label_create(l); lv_obj_set_style_text_opa(s, LV_OPA_60, 0); lv_label_set_text(s, line);
    if (!line[0]) lv_obj_add_flag(s, LV_OBJ_FLAG_HIDDEN);
    if (sub) *sub = s;
    if (spin) *spin = sp;
    return t;
}
static void scan_work(void);
static void do_scan(void) {
#ifdef MENU_PREVIEW_SEARCH                         /* (the emulator's radio answers at once: time for a picture) */
    menu_wait(600000);
#endif
#ifdef MENU_PREVIEW                                /* (sample networks: the emulator has none) */
    static const char *const sample[] = { "Home", "Home 5G Guest", "Neighbor" };
    for (nnets = 0; nnets < 3; nnets++) { memset(&nets[nnets], 0, sizeof nets[0]); strcpy(nets[nnets].ssid, sample[nnets]); nets[nnets].secured = nnets < 2; }   /* (Neighbor: open) */
    strcpy(M.cfg.ssid, "Home");
#ifdef MENU_PREVIEW_NOTICE                         /* (a picture of a notice) */
    wup_notice("Connected to \"Home\"", 1);
#endif
#ifdef MENU_PREVIEW_FAIL                           /* (a picture of a join that did not work) */
    wup_alert("Incorrect Password for \"Home 5G Guest\"", NULL, "OK", NULL, NULL, 0);
#endif
    show(); return;
#endif
    bg(scan_work, show);
}
static void scan_work(void) {                      /* (bg) */
    if (menu_radio()) { nnets = -2; return; }
    int n = wifi_scan(nets, MAXN);
    nnets = n > 0 ? n : 0;
}
static wifi_net join_net;
static wifi_profile_t join_prof;
static int join_use_prof;
static void joining_screen(lv_obj_t *scr) {         /* while it joins: no buttons */
    const char *ss = join_use_prof ? join_prof.ssid : (net_pick < 0 ? other.ssid : nets[net_pick].ssid);
    char t[56]; snprintf(t, sizeof t, TR("Joining %s\xE2\x80\xA6", "Connexion à %s\xE2\x80\xA6"), ss);
    busy(page(scr, "Wi-Fi", ""), t, "", NULL, NULL);
}
static void wifi_screen(lv_obj_t *scr);
static void connect_work(void) {                   /* (bg) */
    if (join_use_prof) fail_why = menu_connect_profile(&join_prof);
    else { fail_why = menu_connect(&join_net, kb_text); memset(kb_text, 0, sizeof kb_text); }
}
static void do_connect(void) {
    const char *ss = join_use_prof ? join_prof.ssid : join_net.ssid;
    if (fail_why) {
        static char t[72]; int pw = !strcmp(fail_why, "Incorrect Password");
        snprintf(t, sizeof t, pw ? TR("Incorrect Password for \"%s\"", "Mot de passe incorrect pour « %s »") : TR("Unable to Join \"%s\"", "Impossible de rejoindre « %s »"), ss);
        wup_alert(t, pw ? NULL : !strcmp(fail_why, "No Address") ? TR("The network gave the GamePad no address.", "Le réseau n'a attribué aucune adresse au GamePad.") : TR("The GamePad joins 5 GHz networks with WPA2 security.", "Le GamePad utilise uniquement les réseaux 5 GHz en WPA2."), "OK", NULL, NULL, 0);
    }
    depth--;                                       /* the joining screen goes. Not joined: the list as it was, to try again */
    if (!fail_why && depth > 0 && (stack[depth] == wifi_screen || stack[depth] == wifi_profiles_screen)) depth--;
    show();
    if (!fail_why) { static char t[64]; snprintf(t, sizeof t, TR("Connected to \"%s\"", "Connecté à « %s »"), ss); wup_notice(t, 1); }
}
static void start_join(void) {
    join_use_prof = 0;
    if (stack[depth] == kb_screen) depth--;        /* (the keyboard goes) */
    stack[++depth] = joining_screen; focus_at[depth] = 0; going = 1; show();
    join_net = net_pick < 0 ? other : nets[net_pick];
    bg(connect_work, do_connect);
}
static void start_join_profile(const wifi_profile_t *p) {
    join_prof = *p;
    join_use_prof = 1;
    stack[++depth] = joining_screen; focus_at[depth] = 0; going = 1; show();
    bg(connect_work, do_connect);
}
/* the network the pad is on: what it was given there, and a way off it (as a console shows its connection) */
static void forget_go(void) {
    menu_forget();
    if (depth > 0) depth--;                        /* (its page goes: the list, searched again) */
    nnets = -1; show();                            /* (no notice: it leaves the list in front of you) */
}
static void on_forget(lv_event_t *e) {
    (void)e; static char t[64]; snprintf(t, sizeof t, TR("Forget \"%s\"", "Oublier « %s »"), M.cfg.ssid);
    wup_alert(t, TR("The GamePad leaves this network and no longer joins it by itself.", "Le GamePad quitte ce réseau et ne s'y reconnectera plus automatiquement."), TR("Forget", "Oublier"), TR("Cancel", "Annuler"), forget_go, 1);
}
static void on_nothing(lv_event_t *e) { (void)e; }   /* (a row that can be moved to, so the list scrolls, and does nothing) */
static void joined_screen(lv_obj_t *scr) {
    lv_obj_t *l = page(scr, M.cfg.ssid, TR("B Back    A Select", "B Retour    A Choisir"));
    uint32_t ip = 0, mask = 0, gw = 0, dns = 0; static char a[4][20], mac[20], sig[24];
    wup_net_info(&ip, &mask, &gw, &dns);
#ifdef MENU_PREVIEW                                /* (a picture from the emulator, which has no Wi-Fi) */
    ip = 0x1704a8c0; mask = 0x00ffffff; gw = dns = 0x0104a8c0;
#endif
    const uint32_t v[4] = { ip, mask, gw, dns };
    const char *what[4] = { TR("IP Address", "Adresse IP"), TR("Subnet Mask", "Masque"), TR("Router", "Routeur"), "DNS" };
    for (int i = 0; i < 4; i++) {
        snprintf(a[i], sizeof a[i], "%u.%u.%u.%u", (unsigned)(v[i] & 255), (unsigned)(v[i] >> 8 & 255), (unsigned)(v[i] >> 16 & 255), (unsigned)(v[i] >> 24));
        row(l, NULL, what[i], v[i] ? a[i] : "\xE2\x80\x94", on_nothing, NULL);
    }
    uint8_t m[8] __attribute__((aligned(4))) = { 0 }; int rssi = wifi_rssi();
#ifdef MENU_PREVIEW
    rssi = -52;
#endif
    if (!wifi_mac(m)) { snprintf(mac, sizeof mac, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]); row(l, NULL, TR("Wi-Fi Address", "Adresse MAC"), mac, on_nothing, NULL); }
    if (rssi < 0) { snprintf(sig, sizeof sig, "%s (%d dBm)", rssi > -60 ? TR("Strong", "Fort") : rssi > -72 ? TR("Good", "Bon") : TR("Weak", "Faible"), rssi); row(l, NULL, "Signal", sig, on_nothing, NULL); }
    row(l, NULL, TR("Security", "Sécurité"), M.cfg.secured ? "WPA2" : TR("None", "Aucune"), on_nothing, NULL);
    row(l, LV_SYMBOL_TRASH, TR("Forget This Network", "Oublier ce réseau"), NULL, on_forget, NULL);
}
static void on_joined(lv_event_t *e) { (void)e; push(joined_screen); }
static const char *wifi_label(const wifi_net *n) {  /* (the list: its security, or why it can't be joined, in a word) */
    static const char *const cant_en[] = { NULL, "WPA3", "Enterprise", "WEP", "WPA", "Wi-Fi 4+ Only" };
    static const char *const cant_fr[] = { NULL, "WPA3", "Entreprise", "WEP", "WPA", "Wi-Fi 4+ uniq." };
    static const char *const sec_en[] = { "Open", "WPA2", "WPA2/WPA3" };
    static const char *const sec_fr[] = { "Ouvert", "WPA2", "WPA2/WPA3" };
    if (n->cant > 0 && n->cant < 6) return M.cfg.lang_fr ? cant_fr[n->cant] : cant_en[n->cant];
    return n->sec >= 0 && n->sec < 3 ? (M.cfg.lang_fr ? sec_fr[n->sec] : sec_en[n->sec]) : NULL;
}
static void on_net(lv_event_t *e) {
    net_pick = (int)(intptr_t)lv_event_get_user_data(e);
    const wifi_net *n = &nets[net_pick];
    int on_it = M.ip[0] && !strcmp(n->ssid, M.cfg.ssid);
#ifdef MENU_PREVIEW
    on_it = !strcmp(n->ssid, M.cfg.ssid);
#endif
    if (on_it) { push(joined_screen); return; }    /* the one it is on: its page */
    if (n->cant) {                                 /* (the radio cannot: wifi_hw.c, cant_join) */
        static char t[72]; snprintf(t, sizeof t, TR("Can't Join \"%s\"", "Impossible de rejoindre « %s »"), n->ssid);
        static const char *const why_en[] = { "",
            "This network uses WPA3 security, which the GamePad doesn't support. Change the router's security to WPA2 or WPA2/WPA3.",
            "This network requires a username and password, which the GamePad doesn't support.",
            "This network uses WEP security, which the GamePad doesn't support. Change the router's security to WPA2.",
            "This network uses WPA security, which the GamePad doesn't support. Change the router's security to WPA2.",
            "This network only allows newer devices. Turn off the router's \"802.11n only\" or \"802.11ac/ax only\" mode." };
        static const char *const why_fr[] = { "",
            "Ce réseau utilise la sécurité WPA3, non prise en charge par le GamePad. Passez le routeur en WPA2 ou WPA2/WPA3.",
            "Ce réseau demande un identifiant et un mot de passe (Enterprise), non pris en charge par le GamePad.",
            "Ce réseau utilise la sécurité WEP, non prise en charge par le GamePad. Passez le routeur en WPA2.",
            "Ce réseau utilise la sécurité WPA, non prise en charge par le GamePad. Passez le routeur en WPA2.",
            "Ce réseau n'autorise que les appareils récents. Désactivez le mode « 802.11n uniquement » ou « 802.11ac/ax uniquement » sur le routeur." };
        int k = n->cant < 6 ? n->cant : 0;
        wup_alert(t, M.cfg.lang_fr ? why_fr[k] : why_en[k], "OK", NULL, NULL, 0);
        return;
    }
    wifi_profile_t saved;
    if (menu_wifi_profile_find(n->ssid, &saved) && saved.secured == (uint8_t)n->secured) {
        start_join_profile(&saved);
        return;
    }
    if (n->secured) { char t[80]; snprintf(t, sizeof t, TR("Enter the password for \"%s\"", "Mot de passe pour « %s »"), n->ssid); ask_password(t, start_join); }
    else { kb_text[0] = 0; start_join(); }
}
/* Other...: a network that hides its name. Its name, then its password (none: an open network) */
static void other_pass(void) { other.secured = kb_text[0] != 0; start_join(); }
static void other_name(void) {
    memset(&other, 0, sizeof other); snprintf(other.ssid, sizeof other.ssid, "%s", kb_text); other.ssid_len = (u8)strlen(other.ssid);
    char t[80]; snprintf(t, sizeof t, TR("Enter the password for \"%s\"", "Mot de passe pour « %s »"), other.ssid);
    ask_text(t, TR("Password", "Mot de passe"), 8, 63, 1, other_pass);
}
static void on_other(lv_event_t *e) { (void)e; net_pick = -1; ask_text(TR("Enter the network's name", "Nom du réseau Wi-Fi"), TR("Network Name", "Nom du réseau"), 1, 32, 0, other_name); }
/* a plain spinner: a quarter of a ring turning at one even speed (LVGL's own also grows and shrinks its arc) */
static void spin(void *o, int32_t v) { lv_arc_set_rotation(o, v); }
static void spinner(lv_obj_t *parent) {
    lv_obj_t *a = lv_arc_create(parent);
    lv_obj_set_size(a, 44, 44); lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE); lv_group_remove_obj(a);
    lv_obj_remove_style(a, NULL, LV_PART_KNOB);
    lv_obj_set_style_arc_width(a, 5, 0); lv_obj_set_style_arc_width(a, 5, LV_PART_INDICATOR);
    lv_arc_set_bg_angles(a, 0, 360); lv_arc_set_angles(a, 0, 90);
    lv_anim_t an; lv_anim_init(&an);
    lv_anim_set_var(&an, a); lv_anim_set_exec_cb(&an, spin); lv_anim_set_values(&an, 0, 360);
    lv_anim_set_duration(&an, 900); lv_anim_set_repeat_count(&an, LV_ANIM_REPEAT_INFINITE); lv_anim_set_path_cb(&an, lv_anim_path_linear);
    lv_anim_start(&an);
}
static void wifi_screen(lv_obj_t *scr) {
    lv_obj_t *l = page(scr, "Wi-Fi", nnets == -1 ? "" : nnets == -2 ? TR("B Back", "B Retour") : TR("B Back    A Join", "B Retour    A Rejoindre"));
    if (nnets == -2) {                                  /* the radio did not come up */
        centred(l);
        lv_obj_t *t = lv_label_create(l); lv_label_set_text(t, TR("Wi-Fi Not Available", "Wi-Fi indisponible")); lv_obj_set_style_text_font(t, &inter_24, 0);
        return;
    }
    if (nnets < 0) {
        busy(l, TR("Searching\xE2\x80\xA6", "Recherche\xE2\x80\xA6"), "", NULL, NULL);
        defer(do_scan);
        return;
    }
    int listed = 0;
    for (int i = 0; i < nnets; i++) {
        int here = M.ip[0] && !strcmp(nets[i].ssid, M.cfg.ssid);
#ifdef MENU_PREVIEW
        here = !strcmp(nets[i].ssid, M.cfg.ssid);
#endif
        listed |= here;
        char lbl[32]; const char *wl = wifi_label(&nets[i]);
        if (!here && menu_wifi_profile_find(nets[i].ssid, NULL))
            snprintf(lbl, sizeof lbl, "%s%s%s", wl ? wl : "", wl ? " \xE2\x80\xA2 " : "", TR("Saved", "Enreg."));
        else snprintf(lbl, sizeof lbl, "%s", wl ? wl : "");
        row(l, here ? LV_SYMBOL_OK : LV_SYMBOL_WIFI, nets[i].ssid, lbl[0] ? lbl : NULL, on_net, (void *)(intptr_t)i);   /* (joined: a checkmark) */
    }
    if (M.ip[0] && !listed) row(l, LV_SYMBOL_OK, M.cfg.ssid, NULL, on_joined, NULL);               /* (joined, and hiding its name) */
    lv_obj_t *o = row(l, LV_SYMBOL_WIFI, TR("Other\xE2\x80\xA6", "Autre\xE2\x80\xA6"), NULL, on_other, NULL);
    lv_obj_set_style_opa(lv_obj_get_child(o, 0), LV_OPA_TRANSP, 0);                              /* (no symbol; its name in line with the others) */
    note(l, nnets ? TR("The GamePad joins 5 GHz networks. Saved networks connect without re-entering the password.", "Le GamePad se connecte aux réseaux 5 GHz. Les réseaux enregistrés se connectent sans ressaisir le mot de passe.")
                  : TR("No networks found. The GamePad uses 5 GHz Wi-Fi only.", "Aucun réseau trouvé. Le GamePad utilise le Wi-Fi 5 GHz uniquement."));
}

/* ---- Saved Wi-Fi Profiles (Settings > Network > Saved Networks): up to 6 networks with auto-fallback */
static wifi_profile_t prof_list[WIFI_PROFILES_MAX];
static int prof_count, prof_del_idx;
static void prof_delete_go(void) {
    if (prof_del_idx < 0 || prof_del_idx >= prof_count) return;
    char ss[33]; snprintf(ss, sizeof ss, "%s", prof_list[prof_del_idx].ssid);
    menu_wifi_profile_delete(ss);
    show();
    char m[64]; snprintf(m, sizeof m, TR("Forgot \"%s\"", "« %s » oublié"), ss);
    wup_notice(m, 1);
}
static void prof_ask_delete(int idx) {
    if (idx < 0 || idx >= prof_count) return;
    prof_del_idx = idx;
    static char t[64];
    snprintf(t, sizeof t, TR("Forget \"%s\"?", "Oublier « %s » ?"), prof_list[idx].ssid);
    wup_alert(t, TR("This saved Wi-Fi profile will be removed.", "Ce profil Wi-Fi enregistré sera supprimé."),
              TR("Forget", "Oublier"), TR("Cancel", "Annuler"), prof_delete_go, 1);
}
static void on_prof_click(lv_event_t *e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= prof_count) return;
    if (M.ip[0] && !strcmp(prof_list[idx].ssid, M.cfg.ssid)) { push(joined_screen); return; }
    start_join_profile(&prof_list[idx]);
}
static void wifi_profiles_screen(lv_obj_t *scr) {
    prof_count = menu_wifi_profiles(prof_list, WIFI_PROFILES_MAX);
    lv_obj_t *l = page(scr, TR("Saved Networks", "Réseaux enregistrés"),
                       prof_count ? TR("X Forget    B Back    A Connect", "X Oublier    B Retour    A Connecter")
                                  : TR("B Back", "B Retour"));
    if (!prof_count) {
        note(l, TR("No saved Wi-Fi networks yet. Join a network in Wi-Fi to save it automatically.",
                   "Aucun réseau Wi-Fi enregistré. Rejoignez un réseau dans Wi-Fi pour le mémoriser automatiquement."));
        return;
    }
    for (int i = 0; i < prof_count; i++) {
        int cur = M.ip[0] && !strcmp(prof_list[i].ssid, M.cfg.ssid);
        const char *st = cur ? TR("Connected", "Connecté") : prof_list[i].secured ? "WPA2" : TR("Open", "Ouvert");
        row(l, cur ? LV_SYMBOL_OK : LV_SYMBOL_WIFI, prof_list[i].ssid, st, on_prof_click, (void *)(intptr_t)i);
    }
    note(l, TR("Up to 6 networks are saved. At startup, the GamePad tries them in order if the primary one is out of range.",
               "Jusqu'à 6 réseaux sont mémorisés. Au démarrage, le GamePad bascule automatiquement si le réseau principal est hors de portée."));
}

/* ---- Settings */
static void file_sharing_screen(lv_obj_t *scr);
static void network_screen(lv_obj_t *scr);
static void appearance_screen(lv_obj_t *scr);
static void system_screen(lv_obj_t *scr);
static void diag_screen(lv_obj_t *scr);
static void on_update(lv_event_t *e);
static void on_open(lv_event_t *e) { push((screen_fn)lv_event_get_user_data(e)); }
static void on_wifi(lv_event_t *e) { (void)e; nnets = -1; push(wifi_screen); }
static void on_theme(lv_event_t *e) { (void)e; M.cfg.light = !M.cfg.light; menu_save(); ui_haptic(); apply_theme(); show(); }
static void on_accent(lv_event_t *e) { (void)e; M.cfg.accent = (unsigned char)((M.cfg.accent + 1) % 6); menu_save(); ui_haptic(); apply_theme(); show(); }
static const char *home_layout_name(void) {
    if (M.cfg.folders) return TR("Folders", "Dossiers");
    return M.cfg.grid ? TR("Grid", "Grille") : TR("List", "Liste");
}
static void cycle_home_layout(void) {
    if (!M.cfg.folders && M.cfg.grid) {
        M.cfg.grid = 0;                          /* Grid -> List */
    } else if (!M.cfg.folders && !M.cfg.grid) {
        M.cfg.folders = 1; M.cfg.grid = 1;       /* List -> Folders (Grid inside) */
    } else {
        M.cfg.folders = 0; M.cfg.grid = 1;       /* Folders -> Grid */
    }
    menu_save();
}
static void on_grid(lv_event_t *e) { (void)e; cycle_home_layout(); ui_haptic(); show(); }
static void on_quick_folder(lv_event_t *e) { (void)e; if (apps_count && home_sel >= 0 && home_sel < apps_count) open_folder_picker(home_sel); }
static void on_sort(lv_event_t *e) { (void)e; M.cfg.sort_size = !M.cfg.sort_size; menu_save(); ui_haptic(); show(); }
static void on_batt_pct(lv_event_t *e) { (void)e; M.cfg.batt_pct = !M.cfg.batt_pct; menu_save(); ui_haptic(); show(); }
static void on_haptic(lv_event_t *e) { (void)e; M.cfg.haptic = !M.cfg.haptic; menu_save(); ui_haptic(); show(); }
static void on_touch_opt(lv_event_t *e) { (void)e; M.cfg.touch_off = !M.cfg.touch_off; menu_save(); ui_haptic(); show(); }
static void on_led_opt(lv_event_t *e) { (void)e; M.cfg.led_off = !M.cfg.led_off; menu_save(); ui_haptic(); show(); }
static void on_boot_screen(lv_event_t *e) { (void)e; M.cfg.boot_off = !M.cfg.boot_off; menu_save(); ui_haptic(); show(); }
static void on_boot_style(lv_event_t *e) { (void)e; bootscreen_style_set((bootscreen_style_get() + 1) % BOOTSCREEN_STYLE_COUNT); ui_haptic(); show(); }
static void on_boot_dur(lv_event_t *e) { (void)e; bootscreen_dur_set((bootscreen_dur_get() + 1) % BOOTSCREEN_DUR_COUNT); ui_haptic(); show(); }
static void boot_preview_run(void) {
    bootscreen_run(1);
    going = 0;
    show();
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);
    led_last = -1;
    home_led();
    gfx_fade(0, 256);
}
static void on_boot_preview(lv_event_t *e) { (void)e; ui_haptic(); defer(boot_preview_run); }
/* ---- Screensaver (auto-launches Sulphon Clock in fullscreen after menu inactivity; 0 KB menu heap cost) ---- */
static const uint32_t saver_ms[4] = { 0, 60000, 120000, 300000 };
static int saver_loaded, saver_min_cfg, saver_ac_cfg = 1;
static void saver_load_cfg(void) {
    if (saver_loaded) return;
    saver_loaded = 1;
    uint8_t v = 0;
    if (fs_read("/config/saver_min", 0, &v, 1) == 1 && v < 4) saver_min_cfg = (int)v;
    if (fs_read("/config/saver_ac",  0, &v, 1) == 1 && v < 2) saver_ac_cfg  = (int)v;
}
static void saver_save_cfg(void) {
    uint8_t m = (uint8_t)(saver_min_cfg & 3), a = (uint8_t)(saver_ac_cfg ? 1 : 0);
    lfs_mkdir(&fs_lfs, "/config");
    fs_write("/config/saver_min", &m, 1);
    fs_write("/config/saver_ac",  &a, 1);
}
static const char *saver_min_label(int m) {
    static const char *const en[4] = { "Off", "1 min", "2 min", "5 min" };
    static const char *const fr[4] = { "Désactivé", "1 min", "2 min", "5 min" };
    int k = (m >= 0 && m < 4) ? m : 0;
    return M.cfg.lang_fr ? fr[k] : en[k];
}
static const char *saver_find_path(void) {
    if (fs_filesize("/apps/sulphon_clock/sulphon_clock.wup") > 0) return "/apps/sulphon_clock/sulphon_clock.wup";
    for (int i = 0; i < apps_count; i++) {
        if (strstr(apps_list[i].path, "sulphon") || strstr(apps_list[i].name, "Sulphon")) return apps_list[i].path;
    }
    return NULL;
}
static void saver_launch_now(void) {
    const char *p = saver_find_path();
    if (!p) {
        wup_alert(TR("Sulphon Clock Not Installed", "Sulphon Clock non installée"),
                  TR("Install \"Sulphon Clock\" from the App Store (Utilities folder) to use it as a screensaver.",
                     "Installez « Sulphon Clock » depuis l'App Store (dossier Utilities) pour l'utiliser en économiseur d'écran."),
                  "OK", NULL, NULL, 0);
        return;
    }
    job_wait();
    const char *err = menu_start_arg(p, "saver");
    if (err) wup_alert(TR("Couldn't Start Screensaver", "Économiseur indisponible"), err, "OK", NULL, NULL, 0);
}
static void on_saver_min(lv_event_t *e) {
    (void)e; saver_load_cfg();
    saver_min_cfg = (saver_min_cfg + 1) & 3;
    saver_save_cfg(); ui_haptic(); show();
}
static void on_saver_ac(lv_event_t *e) {
    (void)e; saver_load_cfg();
    saver_ac_cfg = !saver_ac_cfg;
    saver_save_cfg(); ui_haptic(); show();
}
static void on_saver_preview(lv_event_t *e) { (void)e; ui_haptic(); saver_launch_now(); }
static void on_fav_only(lv_event_t *e) { (void)e; M.cfg.fav_only = !M.cfg.fav_only; menu_save(); ui_haptic(); show(); }
static void on_quick_resume(lv_event_t *e) { (void)e; int idx = last_app_index(); if (idx >= 0) launch_app_idx(idx); }
static void on_quick_files(lv_event_t *e) { (void)e; files_open(); }
static void on_sensorbar(lv_event_t *e) { (void)e; M.cfg.sensorbar = !M.cfg.sensorbar; hw_sensorbar(M.cfg.sensorbar); menu_save(); ui_haptic(); show(); }
static void on_sleep_min(lv_event_t *e) { (void)e; M.cfg.sleep_min = (unsigned char)((M.cfg.sleep_min + 1) & 3); menu_save(); ui_haptic(); show(); }
static void on_screen_off(lv_event_t *e) { (void)e; ui_haptic(); screen_asleep = 1; screen_dimmed = 0; sleep_guard_ms = lv_tick_get(); hw_screen_power(0); home_led(); }
static void power_off_go(void) { wup_power_off(); }
static void on_power_off(lv_event_t *e) {
    (void)e;
    wup_alert(TR("Power Off GamePad?", "Éteindre le GamePad ?"),
              TR("The Wii U GamePad will turn off now.", "Le Wii U GamePad va s'éteindre maintenant."),
              TR("Power Off", "Éteindre"), TR("Cancel", "Annuler"), power_off_go, 1);
}
static void on_lang(lv_event_t *e) { (void)e; M.cfg.lang_fr = !M.cfg.lang_fr; menu_save(); ui_haptic(); show(); }
static void on_sounds(lv_event_t *e) { (void)e; M.cfg.sound_off = !M.cfg.sound_off; menu_save(); ui_haptic(); show(); }
/* Brightness: five levels (20 % to 100 %; the setting is kept in tens, an older one shown at its nearest level), as
   five bars rising to the right of the row, those up to the level filled. A bar tapped, left and right (the row
   selected), or A (one up, then round to 1) set it; it changes at once */
static lv_obj_t *bright_bar[5];
static int bright_level(void) { int l = (M.cfg.brightness + 1) / 2; return l < 1 ? 1 : l > 5 ? 5 : l; }
static void bright_paint(void) {
    if (!bright_row) return;
    int on = lv_obj_has_state(bright_row, LV_STATE_FOCUS_KEY) || lv_obj_has_state(bright_row, LV_STATE_FOCUSED);
    for (int i = 0; i < 5; i++) {
        int lit = i < bright_level();
        lv_obj_set_style_bg_color(bright_bar[i], on ? lv_color_white() : lit ? accent_color() : lv_palette_main(LV_PALETTE_GREY), 0);
        lv_obj_set_style_bg_opa(bright_bar[i], lit ? LV_OPA_COVER : on ? LV_OPA_40 : LV_OPA_30, 0);
    }
}
static void bright_set(int level) {
    if (level < 1) level = 1; if (level > 5) level = 5;
    if (level == bright_level()) return;
    M.cfg.brightness = (uint8_t)(level * 2); hw_backlight(M.cfg.brightness * 10); menu_save();
    sound_click(); ui_haptic(); bright_paint();
}
static void on_bright(lv_event_t *e) { (void)e; bright_set(bright_level() == 5 ? 1 : bright_level() + 1); }
static void on_bright_bar(lv_event_t *e) { bright_set((int)(intptr_t)lv_event_get_user_data(e)); }
static void on_bright_state(lv_event_t *e) { (void)e; bright_paint(); }
static void on_share(lv_event_t *e) { (void)e; M.cfg.share_off = !M.cfg.share_off; menu_save(); show(); }
static void share_pw_done(void) { menu_share_password(kb_text); memset(kb_text, 0, sizeof kb_text); pop(); wup_notice(TR("Password Set", "Mot de passe défini"), 1); }
static void on_share_pw(lv_event_t *e) { (void)e; ask_password(TR("Choose a password for file sharing", "Mot de passe pour le partage FTP"), share_pw_done); }
static void on_login(lv_event_t *e) {
    if (!M.share_auth && !M.share_pass_set) { on_share_pw(e); return; }        /* "Password" needs one first */
    M.share_auth = !M.share_auth; menu_share_save(); show();
}
static void on_boot(lv_event_t *e) { (void)e; M.cfg.autoboot = !M.cfg.autoboot; menu_save(); show(); }
static void dev_flip(void) { M.cfg.debug_off = !M.cfg.debug_off; menu_save(); show(); }
static void on_dev(lv_event_t *e) {
    (void)e;
    if (M.cfg.debug_off) wup_alert(TR("Turn On Developer Mode", "Activer le mode développeur"),
        TR("Tools on your network can then read and change the GamePad's memory and flash.", "Les outils sur votre réseau pourront lire et modifier la mémoire et la flash du GamePad."),
        TR("Turn On", "Activer"), TR("Cancel", "Annuler"), dev_flip, 0);
    else dev_flip();
}

static void fmt_size(char *t, int cap, uint32_t kb);
static void on_storage(lv_event_t *e);
static void appearance_screen(lv_obj_t *scr) {
    lv_obj_t *l = page(scr, TR("Appearance", "Apparence"), TR("B Back    A Select", "B Retour    A Choisir"));
    row(l, LV_SYMBOL_EYE_OPEN, TR("Theme", "Thème"), M.cfg.light ? TR("Light", "Clair") : TR("Dark", "Sombre"), on_theme, NULL);
    lv_obj_t *ar = row(l, WUP_SYMBOL_SUN, TR("Accent Color", "Couleur d'accent"), accent_name(M.cfg.accent), on_accent, NULL);
    lv_obj_t *dot = lv_obj_create(ar);
    lv_obj_remove_style_all(dot); lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_size(dot, 18, 18); lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, accent_color(), 0); lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(dot, 2, 0); lv_obj_set_style_border_color(dot, lv_color_white(), 0);
    row(l, LV_SYMBOL_HOME, TR("Home Layout", "Accueil"), home_layout_name(), on_grid, NULL);
    row(l, LV_SYMBOL_DOWN, TR("App Sort", "Tri des applications"), M.cfg.sort_size ? TR("Size", "Taille") : TR("Name (A-Z)", "Nom (A-Z)"), on_sort, NULL);
    sw_row_icon(l, LV_SYMBOL_OK, TR("Favorites Only on Home", "Favoris uniquement à l'accueil"), M.cfg.fav_only, on_fav_only);
    sw_row_icon(l, LV_SYMBOL_BATTERY_FULL, TR("Battery Percentage", "Pourcentage batterie"), M.cfg.batt_pct, on_batt_pct);
    sw_row_icon(l, WUP_SYMBOL_SUN, TR("Smart HOME LED", "LED bouton HOME"), !M.cfg.led_off, on_led_opt);
    sw_row_icon(l, LV_SYMBOL_POWER, TR("Boot Screen", "Écran de démarrage"), !M.cfg.boot_off, on_boot_screen);
    row(l, LV_SYMBOL_IMAGE, TR("Boot Screen Style", "Style du Boot-Screen"),
        bootscreen_style_label(bootscreen_style_get()), on_boot_style, NULL);
    row(l, WUP_SYMBOL_CLOCK, TR("Boot Screen Duration", "Durée du Boot-Screen"),
        bootscreen_dur_label(bootscreen_dur_get()), on_boot_dur, NULL);
    row(l, LV_SYMBOL_PLAY, TR("Preview Boot Screen", "Aperçu du Boot-Screen"),
        bootscreen_has_custom() ? TR("Custom image", "Image perso.") : bootscreen_style_label(bootscreen_style_get()), on_boot_preview, NULL);
    saver_load_cfg();
    row(l, WUP_SYMBOL_CLOCK, TR("Screensaver (Sulphon)", "Économiseur (Sulphon)"),
        saver_min_label(saver_min_cfg), on_saver_min, NULL);
    row(l, LV_SYMBOL_CHARGE, TR("Screensaver Power", "Mode Économiseur"),
        saver_ac_cfg ? TR("On Charger Only", "Sur secteur uniquement") : TR("Always", "Toujours"), on_saver_ac, NULL);
    row(l, LV_SYMBOL_PLAY, TR("Preview Screensaver", "Aperçu Économiseur"),
        saver_find_path() ? "Sulphon Clock" : TR("Install in Store", "Installer dans Store"), on_saver_preview, NULL);
    sw_row_icon(l, WUP_SYMBOL_CHIP, TR("Haptic Feedback", "Retour haptique"), M.cfg.haptic, on_haptic);
    sw_row_icon(l, LV_SYMBOL_KEYBOARD, TR("Touch Screen in Menu", "Tactile dans le menu"), !M.cfg.touch_off, on_touch_opt);
    note(l, TR("Touch works in the menu and bottom bar when enabled. Always on for keyboard, hardware test and TV remote.",
               "Active le tactile dans tout le menu et la barre inférieure. Toujours actif sur le clavier, le diagnostic et la télécommande TV."));
}
static void add_bright_row(lv_obj_t *l) {
    bright_row = row(l, WUP_SYMBOL_SUN, TR("Brightness", "Luminosité"), NULL, on_bright, NULL);
    lv_obj_t *bars = lv_obj_create(bright_row);
    lv_obj_remove_style_all(bars); lv_obj_set_size(bars, 5 * 12 + 4 * 6, 26); lv_obj_remove_flag(bars, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(bars, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(bars, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(bars, 6, 0);
    for (int i = 0; i < 5; i++) {
        lv_obj_t *br = bright_bar[i] = lv_obj_create(bars);
        lv_obj_remove_style_all(br); lv_obj_set_size(br, 12, 10 + i * 4); lv_obj_set_style_radius(br, 4, 0);
        lv_obj_add_flag(br, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_ext_click_area(br, 8);
        lv_obj_add_event_cb(br, on_bright_bar, LV_EVENT_CLICKED, (void *)(intptr_t)(i + 1));
    }
    lv_obj_add_event_cb(bright_row, on_bright_state, LV_EVENT_FOCUSED, NULL);
    lv_obj_add_event_cb(bright_row, on_bright_state, LV_EVENT_DEFOCUSED, NULL);
    bright_paint();
}
static void quick_screen(lv_obj_t *scr) {
    lv_color_t ac = accent_color();
    lv_obj_set_style_bg_color(scr, lv_color_hex(M.cfg.light ? 0xdde3eb : 0x0b0e14), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_t *card = lv_obj_create(scr);
    lv_obj_remove_style_all(card);
    lv_obj_set_size(card, 640, 428);
    lv_obj_center(card);
    lv_obj_set_style_radius(card, 22, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(M.cfg.light ? 0xffffff : 0x191d24), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_border_color(card, ac, 0);
    lv_obj_set_style_border_opa(card, LV_OPA_50, 0);
    lv_obj_set_style_pad_hor(card, 16, 0); lv_obj_set_style_pad_ver(card, 14, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(card, 8, 0);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    /* Header: title + battery/clock/Wi-Fi summary */
    lv_obj_t *hdr = lv_obj_create(card);
    lv_obj_remove_style_all(hdr); lv_obj_set_size(hdr, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(hdr, 8, 0);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *ttl = lv_label_create(hdr);
    lv_label_set_text(ttl, TR("Quick Menu", "Menu rapide"));
    lv_obj_set_style_text_font(ttl, &inter_24, 0);
    lv_obj_set_style_text_color(ttl, ac, 0);
    char inf[64], ct[16]; ct[0] = 0;
    clock_text(ct, sizeof ct, 0);
    if (M.ip[0] && ct[0]) snprintf(inf, sizeof inf, "%s  \xE2\x80\xA2  %d%%  \xE2\x80\xA2  %s", M.ip, M.power.percent, ct);
    else if (ct[0]) snprintf(inf, sizeof inf, "%d%%  \xE2\x80\xA2  %s", M.power.percent, ct);
    else if (M.ip[0]) snprintf(inf, sizeof inf, "%s  \xE2\x80\xA2  %d%%", M.ip, M.power.percent);
    else snprintf(inf, sizeof inf, "%d%%", M.power.percent);
    lv_obj_t *meta = lv_label_create(hdr);
    lv_label_set_text(meta, inf);
    lv_obj_set_style_text_font(meta, &inter_16, 0);
    lv_obj_set_style_text_opa(meta, LV_OPA_70, 0);

    /* Scrollable quick-action list (right padding keeps the +8px selection pill clear of the scrollbar) */
    lv_obj_t *l = lv_list_create(card);
    lv_obj_set_width(l, LV_PCT(100)); lv_obj_set_flex_grow(l, 1);
    lv_obj_set_style_border_width(l, 0, 0); lv_obj_set_style_radius(l, 12, 0);
    lv_obj_set_style_bg_opa(l, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_left(l, 14, 0); lv_obj_set_style_pad_right(l, 26, 0);
    lv_obj_set_style_pad_ver(l, 4, 0); lv_obj_set_style_pad_row(l, 2, 0);
    lv_obj_set_style_width(l, 5, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(l, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(l, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(l, ac, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(l, LV_OPA_50, LV_PART_SCROLLBAR);

    add_bright_row(l);
    int last_i = last_app_index();
    if (last_i >= 0) row(l, WUP_SYMBOL_CLOCK, TR("Resume Last App", "Reprendre la dernière app"), apps_list[last_i].name, on_quick_resume, NULL);
    row(l, LV_SYMBOL_HOME, TR("Home Layout", "Affichage accueil"), home_layout_name(), on_grid, NULL);
    if (apps_count && home_sel >= 0 && home_sel < apps_count) {
        int fid = folders_get_app(apps_list[home_sel].path, apps_list[home_sel].name);
        row(l, LV_SYMBOL_DIRECTORY, TR("Move App to Folder", "Dossier de l'app"), folder_info(fid)->name, on_quick_folder, NULL);
    }
    row(l, LV_SYMBOL_EYE_OPEN, TR("Theme", "Thème"), M.cfg.light ? TR("Light", "Clair") : TR("Dark", "Sombre"), on_theme, NULL);
    sw_row_icon(l, WUP_SYMBOL_SUN, "Sensor Bar IR", M.cfg.sensorbar, on_sensorbar);
    sw_row_icon(l, LV_SYMBOL_OK, TR("Favorites Only", "Favoris uniquement"), M.cfg.fav_only, on_fav_only);
    row(l, LV_SYMBOL_DIRECTORY, TR("File Explorer", "Explorateur de fichiers"), "/", on_quick_files, NULL);
    row(l, LV_SYMBOL_EYE_CLOSE, TR("Turn Off Screen", "Éteindre l'écran"), NULL, on_screen_off, NULL);
    lv_obj_t *po = row(l, LV_SYMBOL_POWER, TR("Power Off GamePad", "Éteindre le GamePad"), NULL, on_power_off, NULL);
    { lv_color_t red = lv_palette_main(LV_PALETTE_RED);
      lv_obj_set_style_text_color(po, red, 0);
      static const lv_style_selector_t on[] = { LV_STATE_FOCUS_KEY, LV_STATE_FOCUSED, LV_STATE_PRESSED };
      for (unsigned k = 0; k < 3; k++) { lv_obj_set_style_bg_color(po, red, on[k]); lv_obj_set_style_text_color(po, lv_color_white(), on[k]); } }

    lv_obj_t *ftr = lv_label_create(card);
    lv_label_set_text(ftr, TR("B / ZL / HOME Close    Left/Right Brightness    A Select",
                              "B / ZL / HOME Fermer    Gauche/Droite Luminosité    A Choisir"));
    lv_obj_set_style_text_font(ftr, &inter_16, 0);
    lv_obj_set_style_text_opa(ftr, LV_OPA_60, 0);
    lv_obj_set_style_text_align(ftr, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(ftr, LV_PCT(100));
}
static void settings_screen(lv_obj_t *scr) {
    lv_obj_t *l = page(scr, TR("Settings", "Réglages"), TR("B Back    A Select", "B Retour    A Choisir"));
    row(l, LV_SYMBOL_WIFI, TR("Network", "Réseau"), net_label(), on_open, network_screen);
    { char ap[48]; snprintf(ap, sizeof ap, "%s \xE2\x80\xA2 %s", M.cfg.light ? TR("Light", "Clair") : TR("Dark", "Sombre"), home_layout_name());
      row(l, LV_SYMBOL_EYE_OPEN, TR("Appearance", "Apparence"), ap, on_open, appearance_screen); }
    row(l, WUP_SYMBOL_GLOBE, TR("Language", "Langue"), M.cfg.lang_fr ? "Français" : "English", on_lang, NULL);
    sw_row_icon(l, LV_SYMBOL_VOLUME_MAX, TR("Sound Effects", "Effets sonores"), !M.cfg.sound_off, on_sounds);
    add_bright_row(l);
    sw_row_icon(l, WUP_SYMBOL_SUN, "Sensor Bar IR", M.cfg.sensorbar, on_sensorbar);
    { char f[24], v[36]; unsigned size = M.fs_ok ? fs_size_kb() : 0, used = M.fs_ok ? fs_used_kb() : 0;
      fmt_size(f, sizeof f, size > used ? size - used : 0); snprintf(v, sizeof v, TR("%s Free", "%s libres"), f);
      row(l, WUP_SYMBOL_DRIVE, TR("Storage", "Stockage"), M.fs_ok ? v : TR("Not Available", "Indisponible"), on_storage, NULL); }
    row(l, LV_SYMBOL_DIRECTORY, TR("File Explorer", "Explorateur de fichiers"), M.fs_ok ? "/" : TR("Not Available", "Indisponible"), on_quick_files, NULL);
    row(l, LV_SYMBOL_SETTINGS, TR("System", "Système"), "", on_open, system_screen);
}
static const char *region_name(int r) {
    static const char *const en[3] = { "Automatic", "Europe", "United States" };
    static const char *const fr[3] = { "Automatique", "Europe", "États-Unis" };
    int k = (r >= 0 && r < 3) ? r : 0;
    return M.cfg.lang_fr ? fr[k] : en[k];
}
static void on_region(lv_event_t *e) {
    const char *was = menu_country();
    M.cfg.wifi_region = (unsigned char)(intptr_t)lv_event_get_user_data(e) & 3; menu_save();
    const char *now = menu_country();
    int up = wifi_country(now) > 0;
    pop();
    if (up && strcmp(was, now)) wup_alert(TR("Region Changed", "Région modifiée"), TR("Turn the GamePad off and on again to use it.", "Éteignez puis rallumez le GamePad pour l'appliquer."), "OK", NULL, NULL, 0);
}
static void region_screen(lv_obj_t *scr) {
    static const unsigned char order[3] = { 0, 2, 1 };
    lv_obj_t *l = page(scr, TR("Region", "Région"), TR("B Back    A Select", "B Retour    A Choisir"));
    for (int i = 0; i < 3; i++) {
        int r = order[i];
        row(l, r == M.cfg.wifi_region ? LV_SYMBOL_OK : LV_SYMBOL_DUMMY, region_name(r), r ? NULL : region_name(menu_europe() ? 1 : 2), on_region, (void *)(intptr_t)r);
        if (r == M.cfg.wifi_region) focus_at[depth] = i;
    }
    note(l, TR("Automatic uses the region the GamePad was made for. Choose another if you use it elsewhere.",
               "Automatique utilise la région d'origine du GamePad. Choisissez-en une autre si vous l'utilisez ailleurs."));
}
static void network_screen(lv_obj_t *scr) {
    lv_obj_t *l = page(scr, TR("Network", "Réseau"), TR("B Back    A Select", "B Retour    A Choisir"));
    row(l, LV_SYMBOL_WIFI, "Wi-Fi", net_label(), on_wifi, NULL);
    note(l, TR("The network the GamePad joins for file sharing, the Netloader and apps.", "Le réseau utilisé pour le partage FTP, le Netloader et les applications."));
    { int np = menu_wifi_profiles(NULL, 0); char ps[24];
      if (!np) snprintf(ps, sizeof ps, "%s", TR("None", "Aucun"));
      else snprintf(ps, sizeof ps, TR("%d saved", "%d enregistré(s)"), np);
      row(l, LV_SYMBOL_WIFI, TR("Saved Networks", "Réseaux enregistrés"), ps, on_open, wifi_profiles_screen); }
    row(l, WUP_SYMBOL_GLOBE, TR("Region", "Région"), region_name(M.cfg.wifi_region % 3), on_open, region_screen);
    note(l, TR("Where you use the GamePad. It sets the Wi-Fi channels.", "Définit les canaux Wi-Fi autorisés dans votre pays."));
    row(l, LV_SYMBOL_DIRECTORY, TR("File Sharing", "Partage FTP"), M.cfg.share_off ? TR("Off", "Désactivé") : TR("On", "Activé"), on_open, file_sharing_screen);
    note(l, TR("Copy apps and files between a computer and the GamePad.", "Copiez des applications et fichiers entre un PC et le GamePad."));
}
static void file_sharing_screen(lv_obj_t *scr) {
    char f[160];
    lv_obj_t *l = page(scr, TR("File Sharing", "Partage FTP"), TR("B Back    A Select", "B Retour    A Choisir"));
    sw_row(l, TR("File Sharing", "Partage FTP"), !M.cfg.share_off, on_share);
    if (M.cfg.share_off) snprintf(f, sizeof f, "%s", TR("Turn on to copy apps and files between a computer and the GamePad over Wi-Fi.", "Activez pour transférer des fichiers par Wi-Fi (FTP)."));
    else if (!M.ip[0]) snprintf(f, sizeof f, "%s", TR("Join a Wi-Fi network in Network > Wi-Fi to use file sharing.", "Rejoignez un réseau Wi-Fi dans Réseau > Wi-Fi pour utiliser le partage."));
    else snprintf(f, sizeof f, TR("Connect from a computer or phone via FTP (ftp://%s) or Web browser (http://%s).", "Connectez-vous depuis un PC ou smartphone en FTP (ftp://%s) ou navigateur Web (http://%s)."), M.ip, M.ip);
    note(l, f);
    row(l, NULL, TR("Login", "Accès"), M.share_auth ? TR("Password", "Mot de passe") : TR("Anyone", "Libre"), on_login, NULL);
    if (M.share_auth) row(l, NULL, TR("Password", "Mot de passe"), M.share_pass_set ? TR("Set", "Défini") : TR("Not Set", "Aucun"), on_share_pw, NULL);
    note(l, M.share_auth ? TR("Sign in with the user name \"pad\" and this password.", "Connectez-vous avec l'utilisateur « pad » et ce mot de passe.") : TR("Anyone on your network can connect without a password.", "Tout appareil du réseau peut se connecter sans mot de passe."));
}
static void zone_screen(lv_obj_t *scr);
static void date_time_screen(lv_obj_t *scr);
static void reset_screen(lv_obj_t *scr);
static void on_24h(lv_event_t *e) { (void)e; clock_set_24h(!clock_24h()); show(); }
static void on_ampm(lv_event_t *e) { (void)e; clock_set_ampm(!clock_ampm()); show(); }
static void on_tz_auto(lv_event_t *e) { (void)e; clock_set_auto(!clock_auto()); show(); }
static void on_zone(lv_event_t *e) { clock_set_zone((int)(intptr_t)lv_event_get_user_data(e)); pop(); }
static void date_time_screen(lv_obj_t *scr) {
    lv_obj_t *l = page(scr, TR("Date & Time", "Date et heure"), TR("B Back    A Select", "B Retour    A Choisir"));
    sw_row(l, TR("24-Hour Time", "Format 24 heures"), clock_24h(), on_24h);
    if (!clock_24h()) sw_row(l, TR("Show AM/PM", "Afficher AM/PM"), clock_ampm(), on_ampm);
    sw_row(l, TR("Set Time Zone Automatically", "Fuseau horaire automatique"), clock_auto(), on_tz_auto);
    row(l, NULL, TR("Time Zone", "Fuseau horaire"), clock_zone_name(), clock_auto() ? NULL : on_open, zone_screen);
    note(l, clock_auto() ? TR("The time zone comes from your network's location.", "Le fuseau horaire est détecté depuis votre réseau.") : TR("The date and time are set over Wi-Fi.", "La date et l'heure sont synchronisées par Wi-Fi."));
}
static void zone_screen(lv_obj_t *scr) {
    lv_obj_t *l = page(scr, TR("Time Zone", "Fuseau horaire"), TR("B Back    A Select", "B Retour    A Choisir"));
    for (int i = 0; i < clock_nzones; i++) row(l, i == clock_zone() ? LV_SYMBOL_OK : LV_SYMBOL_DUMMY, clock_zones[i].name, NULL, on_zone, (void *)(intptr_t)i);
    focus_at[depth] = clock_zone() < 0 ? 0 : clock_zone();
}
/* ---- Hardware Diagnostic (System > Hardware Test): buttons, sticks, touch, motion, mic, rumble, LED, IR bar */
#define DIAG_NBTN 18
static const struct { unsigned bit; const char *name; } diag_btns[DIAG_NBTN] = {
    { WUP_A, "A" }, { WUP_B, "B" }, { WUP_X, "X" }, { WUP_Y, "Y" },
    { WUP_UP, "UP" }, { WUP_DOWN, "DN" }, { WUP_LEFT, "LT" }, { WUP_RIGHT, "RT" },
    { WUP_L, "L" }, { WUP_R, "R" }, { WUP_ZL, "ZL" }, { WUP_ZR, "ZR" },
    { WUP_PLUS, "+" }, { WUP_MINUS, "-" }, { WUP_L3, "L3" }, { WUP_R3, "R3" },
    { WUP_TV, "TV" }, { WUP_SYNC, "SYNC" },
};
static lv_obj_t *diag_pill[DIAG_NBTN], *diag_dot[2], *diag_stick_lbl[2], *diag_touch_lbl;
static lv_obj_t *diag_accel_lbl, *diag_gyro_lbl, *diag_mic_bar, *diag_mic_lbl;
static lv_obj_t *diag_hw_btn[4], *diag_hw_lbl[4];
static unsigned diag_last_b;
static int diag_mic_on, diag_led_lv, diag_sb_on, diag_mic_peak;
static void home_led(void);
static int cam_save_bmp(const px_t *fb, char *out_name, int cap) {
    if (!M.fs_ok || fs_size_kb() <= fs_used_kb() + 260) return -1;
    lfs_mkdir(&fs_lfs, "/photos");
    char path[48]; int idx = 1;
    for (; idx < 1000; idx++) {
        snprintf(path, sizeof path, "/photos/photo_%03d.bmp", idx);
        if (fs_filesize(path) < 0) break;
    }
    if (idx >= 1000) return -2;
    const uint32_t w = 320, h = 240, img_sz = w * h * 3, file_sz = 54 + img_sz;
    uint8_t hdr[54] = {
        'B','M', (uint8_t)file_sz, (uint8_t)(file_sz >> 8), (uint8_t)(file_sz >> 16), (uint8_t)(file_sz >> 24),
        0,0,0,0, 54,0,0,0, 40,0,0,0,
        (uint8_t)w, (uint8_t)(w >> 8), 0,0, (uint8_t)h, (uint8_t)(h >> 8), 0,0,
        1,0, 24,0, 0,0,0,0,
        (uint8_t)img_sz, (uint8_t)(img_sz >> 8), (uint8_t)(img_sz >> 16), (uint8_t)(img_sz >> 24),
        0x13,0x0b,0,0, 0x13,0x0b,0,0, 0,0,0,0, 0,0,0,0
    };
    if (fs_stream_open(path)) return -3;
    int err = fs_stream_write(hdr, sizeof hdr);
    uint8_t rowbuf[320 * 3];
    for (int y = 239; !err && y >= 0; y--) {               /* BMP is bottom-up, BGR24, 2x downsampled from 640x480 at x=107 */
        const px_t *src = fb + (y * 2) * GFX_W + 107;
        for (int x = 0; x < 320; x++) {
            uint16_t p = src[x * 2];
            rowbuf[x * 3 + 0] = (uint8_t)((p & 31) << 3);
            rowbuf[x * 3 + 1] = (uint8_t)(((p >> 5) & 63) << 2);
            rowbuf[x * 3 + 2] = (uint8_t)(((p >> 11) & 31) << 3);
        }
        err = fs_stream_write(rowbuf, sizeof rowbuf);
    }
    int ce = fs_stream_close();
    if (err || ce) { fs_remove(path); return -4; }
    snprintf(out_name, (size_t)cap, "photo_%03d.bmp", idx);
    return 0;
}
static void cam_draw_hud(int mirror, const char *toast) {
    const px_t bg = RGB(14, 16, 20), fg = RGB(240, 244, 248), dim = RGB(155, 165, 180), ac = RGB(0, 150, 200);
    gfx_fill(0, 0, 107, GFX_H, bg);
    gfx_fill(747, 0, GFX_W - 747, GFX_H, bg);
    gfx_text_c(&font_body, 53, 46, "CAM", ac);
    gfx_text_c(&font_body, 53, 88, mirror ? "MIR ON" : "MIR OFF", dim);
    gfx_text_c(&font_body, 800, 180, "[A]", ac);
    gfx_text_c(&font_body, 800, 208, "Photo", fg);
    gfx_text_c(&font_body, 800, 260, "[X]", ac);
    gfx_text_c(&font_body, 800, 288, TR("Mirror", "Miroir"), fg);
    gfx_text_c(&font_body, 800, 340, "[B]", ac);
    gfx_text_c(&font_body, 800, 368, TR("Back", "Retour"), fg);
    if (toast && toast[0]) {
        px_t tc = toast[0] == 'O' ? RGB(46, 204, 113) : RGB(231, 76, 60);
        gfx_text_c(&font_body, 53, 440, toast, tc);
    }
}
static void cam_run(void) {
    if (diag_mic_on) { hw_mic(0); diag_mic_on = 0; }
    /* Use the inactive 820 KB framebuffer as the 450 KB camera DMA buffer (zero heap usage) */
    WUPK->vblank_wait();
    px_t *disp = (px_t *)WUPK->screen_shown();
    if (disp != (px_t *)WUP_FB0 && disp != (px_t *)WUP_FB1) disp = (px_t *)WUP_FB0;
    uint8_t *cam_buf = (disp == (px_t *)WUP_FB0) ? (uint8_t *)WUP_FB1 : (uint8_t *)WUP_FB0;
    int rc = WUPK->cam_open(cam_buf);
    if (rc < 0) {
        char msg[160];
        snprintf(msg, sizeof msg,
                 TR("The front camera could not be opened on this device (code %d).",
                    "Impossible d'ouvrir la caméra frontale sur cet appareil (code %d)."), rc);
        wup_alert(TR("Camera Not Available", "Caméra indisponible"), msg, "OK", NULL, NULL, 0);
        if (stack[depth] == diag_screen) { hw_mic(1); diag_mic_on = 1; }
        return;
    }
    int mirror = 1, hud_dirty = 1, t_was = 1;
    unsigned prev = wup_buttons();
    char toast[24] = ""; uint32_t toast_until = 0;
    gfx_target(disp, GFX_W, GFX_H);
    gfx_fill(0, 0, GFX_W, GFX_H, RGB(14, 16, 20));
    cam_draw_hud(mirror, toast);
    cache_clean(disp, 0);
    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev; prev = b;
        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        if (td && !t_was && tx >= 747) {
            if (ty >= 155 && ty < 235) pr |= WUP_A;
            else if (ty >= 235 && ty < 315) pr |= WUP_X;
            else if (ty >= 315 && ty < 405) pr |= WUP_B;
        }
        t_was = td;
        if (pr & (WUP_B | WUP_HOME)) break;
        if (pr & WUP_X) { mirror = !mirror; hud_dirty = 1; sound_click(); ui_haptic(); }
        if (WUPK->cam_ready()) {
            WUPK->cam_convert(disp + 107, GFX_W, mirror);
            WUPK->cam_next();
            cache_clean(disp, 0);
        }
        if (pr & WUP_A) {
            sound_click(); ui_haptic();
            char fn[24];
            if (!cam_save_bmp(disp, fn, sizeof fn)) snprintf(toast, sizeof toast, "OK!");
            else snprintf(toast, sizeof toast, "ERR");
            toast_until = lv_tick_get() + 2000;
            hud_dirty = 1;
        }
        if (toast[0] && (int32_t)(lv_tick_get() - toast_until) >= 0) {
            toast[0] = 0; hud_dirty = 1;
        }
        if (hud_dirty) {
            cam_draw_hud(mirror, toast);
            cache_clean(disp, 0);
            hud_dirty = 0;
        }
        menu_poll();
        wup_sleep(10);
    }
    WUPK->cam_close();
    gfx_target_screen();
    memset(cam_buf, 0, WUP_FB_SIZE);
    cache_clean(cam_buf, 0);
    sound_click(); ui_haptic();
    going = 0;
    show();                                                /* rebuild LVGL screen cleanly across double buffers */
}
static void diag_leave(void) {
    if (diag_mic_on) { hw_mic(0); diag_mic_on = 0; }
    if (diag_rumble_on) { hw_rumble(0); diag_rumble_on = 0; }
    diag_led_lv = 0; led_last = -1; home_led();
    diag_sb_on = 0; hw_sensorbar(M.cfg.sensorbar);
    diag_mic_peak = 0;
}
static void diag_paint_hw(void) {
    if (!diag_hw_btn[0]) return;
    lv_color_t ac = accent_color();
    lv_color_t off_bg = lv_color_hex(M.cfg.light ? 0xe5e5ea : 0x2c2c2e);
    lv_color_t off_fg = M.cfg.light ? lv_color_hex(0x202124) : lv_color_hex(0xe5e5ea);
    int on[4] = { diag_rumble_on, diag_led_lv > 0, diag_sb_on, 0 };
    char t[4][36];
    snprintf(t[0], sizeof t[0], TR("[L] Rumble: %s", "[L] Vibreur: %s"), diag_rumble_on ? "ON" : "OFF");
    snprintf(t[1], sizeof t[1], "[R] LED: %d%%", diag_led_lv);
    snprintf(t[2], sizeof t[2], "[X] IR Bar: %s", diag_sb_on ? "ON" : "OFF");
    snprintf(t[3], sizeof t[3], "%s", TR("[Y] Camera", "[Y] Caméra"));
    for (int i = 0; i < 4; i++) {
        lv_obj_set_style_bg_color(diag_hw_btn[i], on[i] ? ac : off_bg, 0);
        lv_label_set_text(diag_hw_lbl[i], t[i]);
        lv_obj_set_style_text_color(diag_hw_lbl[i], on[i] ? lv_color_white() : off_fg, 0);
    }
}
static void diag_toggle_rumble(void) { diag_rumble_on = !diag_rumble_on; haptic_until = 0; hw_rumble(diag_rumble_on); diag_paint_hw(); }
static void diag_cycle_led(void) { diag_led_lv = diag_led_lv == 0 ? 50 : diag_led_lv == 50 ? 100 : 0; hw_home_led(diag_led_lv); diag_paint_hw(); }
static void diag_toggle_sb(void) { diag_sb_on = !diag_sb_on; hw_sensorbar(diag_sb_on); diag_paint_hw(); }
static void on_diag_hw(lv_event_t *e) {
    int which = (int)(intptr_t)lv_event_get_user_data(e);
    sound_click();
    if (which == 0) diag_toggle_rumble();
    else if (which == 1) diag_cycle_led();
    else if (which == 2) diag_toggle_sb();
    else defer(cam_run);
}
static void diag_step(unsigned pressed) {
    if (!diag_info_lbl) return;
    if (pressed & WUP_L) diag_toggle_rumble();
    if (pressed & WUP_R) diag_cycle_led();
    if (pressed & WUP_X) diag_toggle_sb();
    if (pressed & WUP_Y) { defer(cam_run); return; }
    unsigned b = wup_buttons();
    if (b != diag_last_b) {
        lv_color_t ac = accent_color(), off_bg = lv_color_hex(M.cfg.light ? 0xe5e5ea : 0x2c2c2e);
        lv_color_t off_fg = M.cfg.light ? lv_color_hex(0x202124) : lv_color_hex(0xe5e5ea);
        for (int i = 0; i < DIAG_NBTN; i++) {
            int on = (b & diag_btns[i].bit) != 0;
            lv_obj_set_style_bg_color(diag_pill[i], on ? ac : off_bg, 0);
            lv_obj_set_style_text_color(lv_obj_get_child(diag_pill[i], 0), on ? lv_color_white() : off_fg, 0);
        }
        diag_last_b = b;
    }
    for (int s = 0; s < 2; s++) {
        int sx = wup_stick(s, 0), sy = wup_stick(s, 1);
        int cx = sx * 38 / WUP_STICK_MAX, cy = -sy * 38 / WUP_STICK_MAX;
        if (cx < -39) cx = -39; if (cx > 39) cx = 39;
        if (cy < -39) cy = -39; if (cy > 39) cy = 39;
        lv_obj_set_pos(diag_dot[s], 44 + cx - 6, 44 + cy - 6);
        char st[32]; snprintf(st, sizeof st, "%s: %+4d, %+4d", s ? TR("R", "D") : TR("L", "G"), sx, sy);
        if (strcmp(lv_label_get_text(diag_stick_lbl[s]), st)) lv_label_set_text(diag_stick_lbl[s], st);
    }
    int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
    char tt[64];
    if (td) snprintf(tt, sizeof tt, TR("Touch: X=%d  Y=%d", "Tactile : X=%d  Y=%d"), tx, ty);
    else snprintf(tt, sizeof tt, "%s", TR("Touch: Released (tap anywhere)", "Tactile : Relâché (touchez l'écran)"));
    if (strcmp(lv_label_get_text(diag_touch_lbl), tt)) lv_label_set_text(diag_touch_lbl, tt);
    /* Microphone peak meter */
    if (diag_mic_on) {
        static int16_t mic_buf[256];
        int n = hw_mic_read(mic_buf, 256), pk = 0;
        for (int i = 0; i < n; i++) { int v = mic_buf[i] < 0 ? -mic_buf[i] : mic_buf[i]; if (v > pk) pk = v; }
        int pct = pk * 100 / 16000; if (pct > 100) pct = 100;
        diag_mic_peak = pct > diag_mic_peak ? pct : diag_mic_peak * 4 / 5;
        lv_bar_set_value(diag_mic_bar, diag_mic_peak, LV_ANIM_OFF);
        char ml[16]; snprintf(ml, sizeof ml, "%d%%", diag_mic_peak);
        if (strcmp(lv_label_get_text(diag_mic_lbl), ml)) lv_label_set_text(diag_mic_lbl, ml);
    }
    static int dtick;
    if (++dtick % 4 == 1) {
        wup_motion_t m; wup_motion(&m);
        char ma[72], mg[72];
        snprintf(ma, sizeof ma, TR("Accel: X=%+6d  Y=%+6d  Z=%+6d", "Accél : X=%+6d  Y=%+6d  Z=%+6d"), (int)m.accel[0], (int)m.accel[1], (int)m.accel[2]);
        snprintf(mg, sizeof mg, TR("Gyro:  X=%+6d  Y=%+6d  Z=%+6d", "Gyro  : X=%+6d  Y=%+6d  Z=%+6d"), (int)(m.gyro[0] >> 8), (int)(m.gyro[1] >> 8), (int)(m.gyro[2] >> 8));
        if (strcmp(lv_label_get_text(diag_accel_lbl), ma)) lv_label_set_text(diag_accel_lbl, ma);
        if (strcmp(lv_label_get_text(diag_gyro_lbl), mg)) lv_label_set_text(diag_gyro_lbl, mg);
    }
    if (dtick % 15 == 1) {
        sys_power(&M.power);
        int reg = sys_region();
        const char *rstr = reg == 0 ? "JPN" : reg == 1 ? "USA" : reg == 2 ? "EUR" : "?";
        char inf[140];
        snprintf(inf, sizeof inf, TR("Battery: %d%% (raw %d)  |  AC: %s  |  Headphones: %s  |  Vol: %d%%  |  Region: %s",
                                     "Batterie : %d%% (brut %d)  |  Secteur : %s  |  Casque : %s  |  Vol : %d%%  |  Région : %s"),
                 M.power.percent, M.power.raw, M.power.ac ? TR("Yes", "Oui") : TR("No", "Non"),
                 M.power.headphones ? TR("Yes", "Oui") : TR("No", "Non"), wup_volume() * 100 / 255, rstr);
        if (strcmp(lv_label_get_text(diag_info_lbl), inf)) lv_label_set_text(diag_info_lbl, inf);
    }
}
static void diag_screen(lv_obj_t *scr) {
    diag_last_b = ~0u;
    diag_rumble_on = 0; diag_led_lv = 0; diag_sb_on = M.cfg.sensorbar; diag_mic_peak = 0;
    hw_mic(1); diag_mic_on = 1;
    lv_obj_t *l = page(scr, TR("Hardware Test", "Diagnostic matériel"),
                       TR("L Rumble    R LED    X IR    Y Camera    H Back", "L Vibreur    R LED    X IR    Y Caméra    H Retour"));
    lv_obj_remove_flag(l, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_ver(l, 10, 0); lv_obj_set_style_pad_row(l, 10, 0);
    /* Row 1: 18 button pills */
    lv_obj_t *bwrap = lv_obj_create(l);
    lv_obj_remove_style_all(bwrap); lv_obj_set_size(bwrap, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(bwrap, LV_FLEX_FLOW_ROW_WRAP); lv_obj_set_style_pad_column(bwrap, 8, 0); lv_obj_set_style_pad_row(bwrap, 6, 0);
    for (int i = 0; i < DIAG_NBTN; i++) {
        lv_obj_t *p = diag_pill[i] = lv_obj_create(bwrap);
        lv_obj_remove_style_all(p); lv_obj_set_size(p, 78, 30); lv_obj_set_style_radius(p, 8, 0);
        lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
        lv_obj_t *lb = lv_label_create(p); lv_label_set_text(lb, diag_btns[i].name);
        lv_obj_set_style_text_font(lb, &inter_16, 0); lv_obj_center(lb);
    }
    /* Row 2: Dual stick radars + touch, accel/gyro, microphone level */
    lv_obj_t *mid = lv_obj_create(l);
    lv_obj_remove_style_all(mid); lv_obj_set_size(mid, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(mid, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(mid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(mid, 20, 0);
    lv_color_t box_bg = lv_color_hex(M.cfg.light ? 0xf1f3f4 : 0x242629), border = lv_color_hex(M.cfg.light ? 0xdadce0 : 0x3c4043);
    for (int s = 0; s < 2; s++) {
        lv_obj_t *col = lv_obj_create(mid);
        lv_obj_remove_style_all(col); lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN); lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(col, 4, 0);
        lv_obj_t *box = lv_obj_create(col);
        lv_obj_remove_style_all(box); lv_obj_set_size(box, 92, 92); lv_obj_set_style_radius(box, 46, 0);
        lv_obj_set_style_bg_color(box, box_bg, 0); lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(box, 2, 0); lv_obj_set_style_border_color(box, border, 0);
        lv_obj_t *dot = diag_dot[s] = lv_obj_create(box);
        lv_obj_remove_style_all(dot); lv_obj_set_size(dot, 12, 12); lv_obj_set_style_radius(dot, 6, 0);
        lv_obj_set_style_bg_color(dot, accent_color(), 0); lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_pos(dot, 38, 38);
        diag_stick_lbl[s] = lv_label_create(col); lv_label_set_text(diag_stick_lbl[s], "");
        lv_obj_set_style_text_font(diag_stick_lbl[s], &inter_16, 0);
    }
    lv_obj_t *right = lv_obj_create(mid);
    lv_obj_remove_style_all(right); lv_obj_set_flex_grow(right, 1); lv_obj_set_height(right, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(right, 6, 0);
    diag_touch_lbl = lv_label_create(right); lv_label_set_text(diag_touch_lbl, ""); lv_obj_set_style_text_font(diag_touch_lbl, &inter_16, 0);
    diag_accel_lbl = lv_label_create(right); lv_label_set_text(diag_accel_lbl, ""); lv_obj_set_style_text_font(diag_accel_lbl, &inter_16, 0); lv_obj_set_style_text_opa(diag_accel_lbl, LV_OPA_80, 0);
    diag_gyro_lbl = lv_label_create(right); lv_label_set_text(diag_gyro_lbl, ""); lv_obj_set_style_text_font(diag_gyro_lbl, &inter_16, 0); lv_obj_set_style_text_opa(diag_gyro_lbl, LV_OPA_80, 0);
    lv_obj_t *mrow = lv_obj_create(right);
    lv_obj_remove_style_all(mrow); lv_obj_set_size(mrow, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(mrow, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(mrow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(mrow, 10, 0);
    lv_obj_t *mt = lv_label_create(mrow); lv_label_set_text(mt, TR("Mic:", "Micro :")); lv_obj_set_style_text_font(mt, &inter_16, 0);
    diag_mic_bar = lv_bar_create(mrow); lv_obj_set_size(diag_mic_bar, 230, 12); lv_bar_set_range(diag_mic_bar, 0, 100);
    lv_obj_set_style_bg_color(diag_mic_bar, accent_color(), LV_PART_INDICATOR);
    diag_mic_lbl = lv_label_create(mrow); lv_label_set_text(diag_mic_lbl, "0%"); lv_obj_set_style_text_font(diag_mic_lbl, &inter_16, 0); lv_obj_set_style_text_opa(diag_mic_lbl, LV_OPA_70, 0);
    /* Row 3: Interactive hardware output tests (Rumble, HOME LED, IR Sensor Bar, Front Camera) */
    lv_obj_t *hrow = lv_obj_create(l);
    lv_obj_remove_style_all(hrow); lv_obj_set_size(hrow, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(hrow, LV_FLEX_FLOW_ROW); lv_obj_set_style_pad_column(hrow, 10, 0);
    for (int i = 0; i < 4; i++) {
        lv_obj_t *hb = diag_hw_btn[i] = lv_button_create(hrow);
        lv_obj_remove_style_all(hb); lv_obj_set_flex_grow(hb, 1); lv_obj_set_height(hb, 40);
        lv_obj_set_style_radius(hb, 10, 0); lv_obj_set_style_bg_opa(hb, LV_OPA_COVER, 0);
        lv_group_remove_obj(hb);
        lv_obj_add_event_cb(hb, on_diag_hw, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        diag_hw_lbl[i] = lv_label_create(hb); lv_obj_set_style_text_font(diag_hw_lbl[i], &inter_16, 0); lv_obj_center(diag_hw_lbl[i]);
    }
    diag_paint_hw();
    /* Row 4: Power, headphones, volume, region */
    diag_info_lbl = lv_label_create(l); lv_label_set_text(diag_info_lbl, "");
    lv_obj_set_style_text_font(diag_info_lbl, &inter_16, 0); lv_obj_set_style_text_opa(diag_info_lbl, LV_OPA_80, 0);
    diag_step(0);
}
/* ---- NFC / Amiibo Reader & Inspector (System > NFC / Amiibo Reader): scans tags and saves binary dumps to /nfc/ */
enum { NFC_OPENING, NFC_UNAVAIL, NFC_WAIT, NFC_TAG };
static int nfc_state, nfc_open_err, nfc_bytes, nfc_is_amiibo;
static wup_nfc_tag_t nfc_tag;
static uint8_t nfc_dump[231 * 4];
static char nfc_kind[32], nfc_uid_str[36], nfc_proto_str[56], nfc_extra[72], nfc_hex_prev[64];
static void nfc_leave(void) {
    if (nfc_opened) { wup_nfc_release(); wup_nfc_close(); nfc_opened = 0; }
}
static const char *nfc_proto_name(int p) {
    switch (p) {
    case WUP_NFC_T1T: return "Type 1";
    case WUP_NFC_T2T: return "Type 2";
    case WUP_NFC_T3T: return "Type 3 (FeliCa)";
    case WUP_NFC_ISODEP: return "ISO 14443-4";
    case 0x80: return "MIFARE Classic";
    default: return TR("Unknown", "Inconnu");
    }
}
static void nfc_open_work(void) { nfc_open_err = wup_nfc_open(); }
static void nfc_open_done(void) {
    if (stack[depth] != nfc_screen) { if (!nfc_open_err) wup_nfc_close(); return; }
    if (nfc_open_err) { nfc_opened = 0; nfc_state = NFC_UNAVAIL; }
    else { nfc_opened = 1; nfc_state = NFC_WAIT; }
    show();
}
static void nfc_read_tag(const wup_nfc_tag_t *t) {
    nfc_tag = *t; nfc_bytes = 0; nfc_is_amiibo = 0; nfc_extra[0] = 0; nfc_hex_prev[0] = 0;
    int k = 0;
    for (int i = 0; i < t->uid_len && i < 10; i++) k += snprintf(nfc_uid_str + k, sizeof nfc_uid_str - k, i ? ":%02X" : "%02X", t->uid[i]);
    snprintf(nfc_proto_str, sizeof nfc_proto_str, "%s  \xE2\x80\xA2  ATQA %02X%02X  \xE2\x80\xA2  SAK %02X",
             nfc_proto_name(t->protocol), t->atqa[0], t->atqa[1], t->sak);
    snprintf(nfc_kind, sizeof nfc_kind, "%s", nfc_proto_name(t->protocol));
    if (t->protocol == WUP_NFC_T2T) {
        int pages = wup_nfc_t2_pages();
        if (pages <= 0) pages = 16; /* MIFARE Ultralight fallback */
        if (pages > 231) pages = 231;
        if (!wup_nfc_t2_read(0, pages, nfc_dump)) {
            nfc_bytes = pages * 4;
            const char *nm = pages == 45 ? "NTAG213" : pages == 135 ? "NTAG215" : pages == 231 ? "NTAG216"
                           : pages == 20 || pages == 41 ? "Ultralight EV1" : "Type 2 / Ultralight";
            if (pages == 135 && nfc_dump[0x0c] == 0xf1 && nfc_dump[0x0d] == 0x10 && nfc_dump[0x0e] == 0xff && nfc_dump[0x0f] == 0xee) {
                nfc_is_amiibo = 1;
                snprintf(nfc_kind, sizeof nfc_kind, "amiibo (NTAG215)");
                const uint8_t *id = nfc_dump + 21 * 4;
                snprintf(nfc_extra, sizeof nfc_extra, TR("Figure %02X%02X%02X%02X %02X%02X%02X%02X  (%d B)",
                                                         "Figurine %02X%02X%02X%02X %02X%02X%02X%02X  (%d o)"),
                         id[0], id[1], id[2], id[3], id[4], id[5], id[6], id[7], nfc_bytes);
            } else {
                snprintf(nfc_kind, sizeof nfc_kind, "%s", nm);
                snprintf(nfc_extra, sizeof nfc_extra, TR("%d bytes read (%d pages)", "%d octets lus (%d pages)"), nfc_bytes, pages);
            }
            int h = 0;
            for (int i = 0; i < 12 && i < nfc_bytes; i++) h += snprintf(nfc_hex_prev + h, sizeof nfc_hex_prev - h, i ? " %02X" : "%02X", nfc_dump[i]);
        } else {
            snprintf(nfc_extra, sizeof nfc_extra, "%s", TR("Tag detected (memory unreadable)", "Tag détecté (mémoire illisible)"));
        }
    } else {
        snprintf(nfc_extra, sizeof nfc_extra, "%s", TR("UID read (non-Type 2 tag)", "UID lu (tag hors Type 2)"));
    }
    nfc_state = NFC_TAG;
    sound_note(1); ui_haptic();
    show();
}
static void on_nfc_save(lv_event_t *e) {
    (void)e;
    if (!M.fs_ok || nfc_bytes <= 0) { wup_notice(TR("Storage Not Available", "Stockage indisponible"), 0); return; }
    char hex[24]; int k = 0;
    for (int i = 0; i < nfc_tag.uid_len && i < 10; i++) k += snprintf(hex + k, sizeof hex - k, "%02X", nfc_tag.uid[i]);
    char path[64], msg[84];
    snprintf(path, sizeof path, "/nfc/%s_%s.bin", nfc_is_amiibo ? "amiibo" : "tag", hex);
    lfs_mkdir(&fs_lfs, "/nfc");
    if (fs_write(path, nfc_dump, (uint32_t)nfc_bytes)) {
        wup_notice(TR("Couldn't Save Dump", "Enregistrement impossible"), 0);
        return;
    }
    snprintf(msg, sizeof msg, TR("Saved: %s", "Enregistré : %s"), path);
    wup_notice(msg, 1);
}
static void nfc_rescan(void) {
    if (nfc_opened) wup_nfc_release();
    nfc_state = NFC_WAIT;
    show();
}
static void on_nfc_rescan(lv_event_t *e) { (void)e; nfc_rescan(); }
static void nfc_step(unsigned pressed) {
    static uint32_t last_poll;
    if (stack[depth] != nfc_screen) return;
    if (nfc_state == NFC_TAG && (pressed & WUP_X)) { nfc_rescan(); return; }
    if (!nfc_opened || nfc_state != NFC_WAIT) return;
    if (lv_tick_elaps(last_poll) < 80) return;
    last_poll = lv_tick_get();
    wup_nfc_tag_t t;
    if (wup_nfc_poll(&t) == 1) nfc_read_tag(&t);
}
static void nfc_open_start(void) { bg(nfc_open_work, nfc_open_done); }
static void nfc_screen(lv_obj_t *scr) {
    if (nfc_state == NFC_OPENING) {
        busy(page(scr, TR("NFC / Amiibo Reader", "Lecteur NFC / Amiibo"), ""),
             TR("Starting NFC Reader\xE2\x80\xA6", "Démarrage du lecteur NFC\xE2\x80\xA6"), "", NULL, NULL);
        defer(nfc_open_start);
        return;
    }
    if (nfc_state == NFC_UNAVAIL) {
        lv_obj_t *s1, *sp;
        busy(page(scr, TR("NFC / Amiibo Reader", "Lecteur NFC / Amiibo"), TR("B Back", "B Retour")),
             TR("NFC Reader Not Available", "Lecteur NFC indisponible"),
             TR("Requires a real Wii U GamePad with NFC hardware.", "Nécessite un vrai Wii U GamePad avec lecteur NFC."), &s1, &sp);
        lv_obj_add_flag(sp, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    if (nfc_state == NFC_WAIT) {
        busy(page(scr, TR("NFC / Amiibo Reader", "Lecteur NFC / Amiibo"), TR("B Back", "B Retour")),
             TR("Hold a Tag or Amiibo to the NFC Mark", "Approchez un tag ou un Amiibo du capteur NFC"),
             TR("Lower left, under the screen.", "En bas à gauche, sous l'écran."), NULL, NULL);
        return;
    }
    lv_obj_t *l = page(scr, nfc_kind, TR("X New Scan    B Back    A Select", "X Nouveau scan    B Retour    A Choisir"));
    row(l, WUP_SYMBOL_CHIP, "UID", nfc_uid_str, on_nothing, NULL);
    row(l, NULL, TR("Protocol", "Protocole"), nfc_proto_str, on_nothing, NULL);
    if (nfc_extra[0]) row(l, NULL, nfc_is_amiibo ? "Amiibo" : TR("Data", "Données"), nfc_extra, on_nothing, NULL);
    if (nfc_hex_prev[0]) row(l, NULL, TR("Header (Hex)", "En-tête (Hex)"), nfc_hex_prev, on_nothing, NULL);
    if (nfc_bytes > 0 && M.fs_ok)
        row(l, LV_SYMBOL_DOWNLOAD, TR("Save Dump to /nfc/", "Sauvegarder le dump (/nfc/)"), nfc_is_amiibo ? "540 o (.bin)" : ".bin", on_nfc_save, NULL);
    row(l, LV_SYMBOL_REFRESH, TR("Scan Another Tag", "Scanner un autre tag"), NULL, on_nfc_rescan, NULL);
}
static void on_nfc(lv_event_t *e) { (void)e; nfc_state = NFC_OPENING; push(nfc_screen); }

static void system_screen(lv_obj_t *scr) {
    lv_obj_t *l = page(scr, TR("System", "Système"), TR("B Back    A Select", "B Retour    A Choisir"));
    menu_refresh_info();
    row(l, LV_SYMBOL_POWER, TR("Boot", "Démarrage"), M.cfg.autoboot ? TR("Autoboot", "Automatique") : TR("Hold A", "Maintenir A"), on_boot, NULL);
    note(l, M.cfg.autoboot ? TR("This menu opens every time the GamePad turns on.", "Ce menu s'ouvre automatiquement à chaque allumage du GamePad.") : TR("Hold A while turning the GamePad on to open this menu.", "Maintenez A en allumant le GamePad pour ouvrir ce menu."));
    { char t[40]; if (!clock_text(t, sizeof t, 1)) strcpy(t, TR("Not Set", "Non réglée")); row(l, WUP_SYMBOL_CLOCK, TR("Date & Time", "Date et heure"), t, on_open, date_time_screen); }
    row(l, WUP_SYMBOL_CLOCK, TR("Screen Sleep", "Veille écran"), sleep_name(M.cfg.sleep_min), on_sleep_min, NULL);
    row(l, LV_SYMBOL_DOWNLOAD, TR("Software Update", "Mise à jour logicielle"), NULL, on_update, NULL);
    row(l, WUP_SYMBOL_TERMINAL, TR("Receive PC Update", "Recevoir une mise à jour PC"), NULL, on_open, pc_wait_screen);
    row(l, WUP_SYMBOL_CHIP, TR("NFC / Amiibo Reader", "Lecteur NFC / Amiibo"), NULL, on_nfc, NULL);
    row(l, WUP_SYMBOL_CHIP, TR("Hardware Test", "Diagnostic matériel"), NULL, on_open, diag_screen);
    sw_row_icon(l, WUP_SYMBOL_TERMINAL, TR("Developer Mode", "Mode développeur"), !M.cfg.debug_off, on_dev);
    note(l, TR("Lets development tools on your network read and change the GamePad's memory and flash. Keep it off unless you need it.",
               "Autorise les outils réseau à lire/modifier la mémoire et la flash du GamePad. Laissez désactivé sauf besoin."));
    row(l, WUP_SYMBOL_CHIP, "Firmware", M.firmware, NULL, NULL);
    row(l, LV_SYMBOL_EYE_CLOSE, TR("Turn Off Screen", "Éteindre l'écran"), NULL, on_screen_off, NULL);
    lv_obj_t *po = row(l, LV_SYMBOL_POWER, TR("Power Off GamePad", "Éteindre le GamePad"), NULL, on_power_off, NULL);
    { lv_color_t red = lv_palette_main(LV_PALETTE_RED);
      lv_obj_set_style_text_color(po, red, 0);
      static const lv_style_selector_t on[] = { LV_STATE_FOCUS_KEY, LV_STATE_FOCUSED, LV_STATE_PRESSED };
      for (unsigned k = 0; k < 3; k++) { lv_obj_set_style_bg_color(po, red, on[k]); lv_obj_set_style_text_color(po, lv_color_white(), on[k]); } }
    row(l, LV_SYMBOL_REFRESH, TR("Reset", "Réinitialiser"), NULL, on_open, reset_screen);
}

/* ---- Reset: erase all content and settings; then the GamePad is turned off by hand */
static lv_obj_t *erase_title, *erase_sub, *erase_spin;
static int erase_r;
static void erase_work(void) { erase_r = menu_reset(NULL); }   /* (bg: the spinner turns by itself) */
static void do_erase(void) {
    int r = erase_r;
    lv_obj_add_flag(erase_spin, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(erase_title, r ? TR("Not Everything Was Erased", "Effacement incomplet") : TR("Erased", "Effacé"));
    lv_label_set_text(erase_sub, TR("You can now turn off the Wii U GamePad", "Vous pouvez maintenant éteindre le Wii U GamePad"));
}
static void erasing_screen(lv_obj_t *scr) {
    erase_title = busy(page(scr, TR("Reset", "Réinitialiser"), ""), TR("Erasing\xE2\x80\xA6", "Effacement\xE2\x80\xA6"), TR("Don't turn off the GamePad.", "N'éteignez pas le GamePad."), &erase_sub, &erase_spin);
}
static void erase_go(void) { push(erasing_screen); bg(erase_work, do_erase); }
static void on_erase(lv_event_t *e) {
    (void)e;
    wup_alert(TR("Erase All Content and Settings", "Tout effacer"),
              TR("Apps, their data, Wi-Fi and all settings are erased. This can't be undone.", "Les applications, leurs données, le Wi-Fi et tous les réglages seront effacés. Action irréversible."),
              TR("Erase", "Effacer"), TR("Cancel", "Annuler"), erase_go, 1);
}
static const char *tr_catalog_why(int e) {
    if (!M.cfg.lang_fr) return catalog_why(e);
    static const char *const why_fr[] = {
        "Non connecté au Wi-Fi.", "L'heure n'est pas encore synchronisée.", "Le catalogue est inaccessible.", "La connexion n'est pas sécurisée.",
        "Impossible de lire le catalogue.", "Le téléchargement est corrompu.", "Espace de stockage insuffisant.", "Impossible d'écrire les fichiers.",
        "Mémoire insuffisante.",
    };
    return e >= CATALOG_ENOWIFI && e <= CATALOG_ENOMEM ? why_fr[e - CATALOG_ENOWIFI] : "Une erreur est survenue.";
}
/* ---- Software Update: the newest release of wup-homebrew from GitHub (common/release.c). Checking, then up to date,
   or the version on offer; installing (the bar; no way back while it writes); then done: the new kernel and menu run
   from the next start */
/* ---- Software Update (Releases list + changelog + free version choice) */
static release_t rels[RELEASES_MAX];
static int rel_count, upd_pick, upd_err, upd_state;
enum { UPD_CHECKING, UPD_LIST, UPD_INSTALLING, UPD_DONE, UPD_FAILED };
static lv_obj_t *upd_sub, *upd_spin, *upd_bar;
static void upd_progress(int pct) { job_pct = pct; }   /* (bg: the bar is set on the screen's thread, ui_step) */
static int rel_cmp(const char *v) {
    if (version_newer(v, MENU_VERSION)) return 1;      /* newer */
    if (version_newer(MENU_VERSION, v)) return -1;     /* older */
    return 0;                                          /* same (installed) */
}
static void upd_check_work(void) {                     /* (bg) */
    catalog_idle = NULL;
    upd_err = release_list(rels, RELEASES_MAX, &rel_count);
    upd_state = upd_err ? UPD_FAILED : UPD_LIST;
}
static void upd_check(void) { bg(upd_check_work, show); }
static void upd_install_work(void) {                   /* (bg) */
    catalog_idle = NULL;
    upd_err = (upd_pick >= 0 && upd_pick < rel_count) ? release_install(&rels[upd_pick], upd_progress) : CATALOG_EFORMAT;
}
static void upd_install_done(void) {
    upd_bar = 0;
    upd_state = upd_err ? UPD_FAILED : UPD_DONE;
    show();
}
static void upd_go(void) {
    upd_state = UPD_INSTALLING;
    show();
    bg(upd_install_work, upd_install_done);
}
static void upd_confirm_go(void) {
    pop();                                             /* leave detail screen back to update_screen */
    upd_go();
}
static void upd_off(void) { menu_wait(3000); wup_power_off(); }   /* (as the Wii U restarts after its update) */
/* one line, centred, as the Wii U's System Update shows each step */
static void upd_say(lv_obj_t *scr, const char *hints, const char *title, const char *line) {
    busy(page(scr, TR("Software Update", "Mises à jour"), hints), title, line, &upd_sub, &upd_spin);
    lv_obj_add_flag(upd_spin, LV_OBJ_FLAG_HIDDEN);
    if (!line[0]) lv_obj_add_flag(upd_sub, LV_OBJ_FLAG_HIDDEN);
}
static void on_upd_install_click(lv_event_t *e) {
    (void)e;
    if (upd_pick < 0 || upd_pick >= rel_count || !rels[upd_pick].url[0]) return;
    const release_t *r = &rels[upd_pick];
    int cmp = rel_cmp(r->version);
    char ttl[72], body[180];
    snprintf(ttl, sizeof ttl, cmp > 0 ? TR("Install v%s?", "Installer v%s ?")
                            : cmp < 0 ? TR("Downgrade to v%s?", "Revenir à v%s ?")
                                      : TR("Reinstall v%s?", "Réinstaller v%s ?"), r->version);
    snprintf(body, sizeof body,
             TR("The GamePad will install wup-homebrew v%s (%u KB) and turn off when done.",
                "Le GamePad va installer wup-homebrew v%s (%u Ko) puis s'éteindre à la fin."),
             r->version, (unsigned)r->size_kb);
    wup_alert(ttl, body, TR("Install", "Installer"), TR("Cancel", "Annuler"), upd_confirm_go, 0);
}
static void fmt_date(char *out, size_t cap, const char *iso) {
    if (!iso || !iso[0]) { out[0] = 0; return; }
    if (M.cfg.lang_fr && strlen(iso) >= 10 && iso[4] == '-' && iso[7] == '-')
        snprintf(out, cap, "%.2s/%.2s/%.4s", iso + 8, iso + 5, iso);
    else
        snprintf(out, cap, "%.10s", iso);
}
static lv_obj_t *status_pill(lv_obj_t *parent, const char *text, uint32_t hex_color) {
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_remove_style_all(p);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(p, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(p, 8, 0);
    lv_obj_set_style_bg_color(p, lv_color_hex(hex_color), 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(p, 1, 0);
    lv_obj_set_style_border_color(p, lv_color_white(), 0);
    lv_obj_set_style_border_opa(p, LV_OPA_40, 0);
    lv_obj_set_style_pad_hor(p, 8, 0);
    lv_obj_set_style_pad_ver(p, 3, 0);
    lv_obj_t *lb = lv_label_create(p);
    lv_label_set_text(lb, text);
    lv_obj_set_style_text_font(lb, &inter_16, 0);
    lv_obj_set_style_text_color(lb, lv_color_white(), 0);
    return p;
}
static void upd_detail_screen(lv_obj_t *scr) {
    if (upd_pick < 0 || upd_pick >= rel_count) { pop(); return; }
    const release_t *r = &rels[upd_pick];
    int cmp = rel_cmp(r->version);
    char hdr[48], sz[24], dt[20];
    snprintf(hdr, sizeof hdr, "Release v%s", r->version);
    lv_obj_t *l = page(scr, hdr, TR("B Back    A Select", "B Retour    A Choisir"));

    if (r->url[0]) {
        fmt_size(sz, sizeof sz, r->size_kb);
        const char *act = cmp > 0 ? TR("Install Update", "Installer cette mise à jour")
                        : cmp < 0 ? TR("Install Older Version", "Revenir à cette version")
                                  : TR("Reinstall This Version", "Réinstaller cette version");
        row(l, LV_SYMBOL_DOWNLOAD, act, sz, on_upd_install_click, NULL);
    } else {
        row(l, NULL, TR("No Update Package Attached", "Aucun fichier de mise à jour joint"), NULL, on_nothing, NULL);
    }

    const char *st = cmp > 0 ? TR("Newer than installed", "Plus récente que l'actuelle")
                   : cmp < 0 ? TR("Older than installed", "Plus ancienne que l'actuelle")
                             : TR("Currently installed", "Actuellement installée");
    row(l, NULL, TR("Status", "État"), st, on_nothing, NULL);
    fmt_date(dt, sizeof dt, r->date);
    if (dt[0]) row(l, NULL, TR("Date", "Date"), dt, on_nothing, NULL);

    /* Release notes / changelog card */
    lv_obj_t *box = lv_obj_create(l);
    lv_obj_remove_style_all(box);
    lv_obj_set_width(box, LV_PCT(100));
    lv_obj_set_height(box, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(box, M.cfg.light ? lv_color_hex(0xffffff) : lv_color_hex(0x262626), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 12, 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_border_color(box, M.cfg.light ? lv_color_hex(0xdce2ec) : lv_color_hex(0x3e3e3e), 0);
    lv_obj_set_style_pad_all(box, 16, 0);
    lv_obj_set_style_margin_top(box, 6, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(box, 8, 0);

    lv_obj_t *nt = lv_label_create(box);
    lv_label_set_text(nt, TR("Release Notes", "Résumé de la version"));
    lv_obj_set_style_text_font(nt, &inter_16, 0);
    lv_obj_set_style_text_color(nt, accent_color(), 0);

    if (r->title[0]) {
        lv_obj_t *rt = lv_label_create(box);
        lv_label_set_text(rt, r->title);
        lv_label_set_long_mode(rt, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(rt, LV_PCT(100));
        lv_obj_set_style_text_font(rt, &inter_20, 0);
        lv_obj_set_style_text_color(rt, M.cfg.light ? lv_color_hex(0x111827) : lv_color_hex(0xf8fafc), 0);
    }

    lv_obj_t *nb = lv_label_create(box);
    lv_label_set_text(nb, r->notes[0] ? r->notes : TR("No description provided for this release.", "Aucune note de version renseignée."));
    lv_label_set_long_mode(nb, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(nb, LV_PCT(100));
    lv_obj_set_style_text_font(nb, &inter_16, 0);
    lv_obj_set_style_text_color(nb, M.cfg.light ? lv_color_hex(0x1e2430) : lv_color_hex(0xe8edf5), 0);
    lv_obj_set_style_text_line_space(nb, 2, 0);
}
static void on_rel_pick(lv_event_t *e) {
    upd_pick = (int)(intptr_t)lv_event_get_user_data(e);
    push(upd_detail_screen);
}
static lv_obj_t *rel_row(lv_obj_t *list, const release_t *r, int idx) {
    int cmp = rel_cmp(r->version);
    const char *ico = cmp > 0 ? LV_SYMBOL_DOWNLOAD : cmp == 0 ? LV_SYMBOL_OK : WUP_SYMBOL_CLOCK;
    lv_obj_t *b = lv_list_add_button(list, ico, NULL);
    lv_obj_set_style_pad_ver(b, 12, 0);
    lv_obj_set_style_pad_column(b, 12, 0);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    wup_lvgl_row(b);
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_FOCUSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_t *im = lv_obj_get_child(b, 0);
    lv_obj_set_width(im, 28); lv_image_set_inner_align(im, LV_IMAGE_ALIGN_CENTER);

    lv_obj_t *col = lv_obj_create(b);
    lv_obj_remove_style_all(col);
    lv_obj_remove_flag(col, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(col, 0, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(col, 3, 0);

    char ver[24];
    snprintf(ver, sizeof ver, "v%s", r->version);
    lv_obj_t *vl = lv_label_create(col);
    lv_label_set_text(vl, ver);
    lv_obj_set_width(vl, LV_PCT(100));
    lv_label_set_long_mode(vl, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(vl, &inter_20, 0);

    if (r->title[0]) {
        lv_obj_t *tl = lv_label_create(col);
        lv_label_set_text(tl, r->title);
        lv_obj_set_width(tl, LV_PCT(100));
        lv_label_set_long_mode(tl, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_font(tl, &inter_16, 0);
        lv_obj_set_style_text_opa(tl, LV_OPA_70, 0);
        lv_obj_set_style_text_line_space(tl, 2, 0);
    }

    lv_obj_t *rc = lv_obj_create(b);
    lv_obj_remove_style_all(rc);
    lv_obj_remove_flag(rc, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(rc, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(rc, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(rc, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_row(rc, 4, 0);

    if (cmp > 0) status_pill(rc, TR("NEW", "NOUVELLE"), 0xf59e0b);
    else if (cmp == 0) status_pill(rc, TR("INSTALLED", "INSTALLÉE"), 0x10b981);

    char dt[20];
    fmt_date(dt, sizeof dt, r->date);
    if (dt[0]) {
        lv_obj_t *dl = lv_label_create(rc);
        lv_label_set_text(dl, dt);
        lv_obj_set_style_text_font(dl, &inter_16, 0);
        lv_obj_set_style_text_opa(dl, LV_OPA_80, 0);
    }
    if (cmp < 0 && r->size_kb > 0) {
        char sz[20];
        fmt_size(sz, sizeof sz, r->size_kb);
        lv_obj_t *sl = lv_label_create(rc);
        lv_label_set_text(sl, sz);
        lv_obj_set_style_text_font(sl, &inter_16, 0);
        lv_obj_set_style_text_opa(sl, LV_OPA_60, 0);
    }

    lv_obj_add_event_cb(b, on_rel_pick, LV_EVENT_CLICKED, (void *)(intptr_t)idx);
    return b;
}
static void update_screen(lv_obj_t *scr) {
    switch (upd_state) {
    case UPD_CHECKING:
#ifndef MENU_PREVIEW
        if (!M.ip[0]) { upd_say(scr, TR("B Back", "B Retour"), TR("Wi-Fi Not Connected", "Wi-Fi non connecté"), TR("Join a network in Settings.", "Rejoignez un réseau dans Réglages.")); break; }
#endif
        busy(page(scr, TR("Software Update", "Mises à jour"), ""), TR("Loading Releases\xE2\x80\xA6", "Chargement des versions\xE2\x80\xA6"), "", NULL, NULL);
        defer(upd_check);
        break;
    case UPD_LIST: {
        int has_new = rel_count > 0 && rels[0].url[0] && version_newer(rels[0].version, MENU_VERSION);
        lv_obj_t *l = page(scr, TR("Releases", "Mises à jour (Releases)"),
                           TR("Y Refresh    B Back    A Details", "Y Actualiser    B Retour    A Détails"));

        lv_obj_t *ban = lv_obj_create(l);
        lv_obj_remove_style_all(ban);
        lv_obj_remove_flag(ban, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(ban, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_style_pad_hor(ban, 16, 0);
        lv_obj_set_style_pad_top(ban, 6, 0);
        lv_obj_set_style_pad_bottom(ban, 12, 0);
        lv_obj_set_flex_flow(ban, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(ban, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

        char cur[48];
        snprintf(cur, sizeof cur, TR("Current version: v%s", "Version installée : v%s"), MENU_VERSION);
        lv_obj_t *cl = lv_label_create(ban);
        lv_label_set_text(cl, cur);
        lv_obj_set_style_text_font(cl, &inter_16, 0);
        lv_obj_set_style_text_opa(cl, LV_OPA_70, 0);

        if (has_new) {
            char avail[48];
            snprintf(avail, sizeof avail, TR("v%s available", "v%s disponible"), rels[0].version);
            status_pill(ban, avail, 0xf59e0b);
        } else {
            status_pill(ban, TR("Up to date", "À jour"), 0x10b981);
        }

        for (int i = 0; i < rel_count; i++)
            rel_row(l, &rels[i], i);
        break;
    }
    case UPD_INSTALLING: {
        char ttl[64];
        if (upd_pick >= 0 && upd_pick < rel_count)
            snprintf(ttl, sizeof ttl, TR("Installing v%s\xE2\x80\xA6", "Installation de v%s\xE2\x80\xA6"), rels[upd_pick].version);
        else
            snprintf(ttl, sizeof ttl, "%s", TR("Installing\xE2\x80\xA6", "Installation\xE2\x80\xA6"));
        lv_obj_t *l = page(scr, TR("Software Update", "Mises à jour"), "");
        busy(l, ttl, TR("Don't turn off the GamePad.", "N'éteignez pas le GamePad."), &upd_sub, &upd_spin);
        upd_bar = lv_bar_create(l); lv_obj_set_size(upd_bar, 360, 8); lv_bar_set_range(upd_bar, 0, 100); lv_obj_set_style_margin_top(upd_bar, 14, 0);
        break;
    }
    case UPD_DONE: upd_say(scr, "", TR("Update Complete", "Mise à jour terminée"), TR("The GamePad will now turn off.", "Le GamePad va maintenant s'éteindre.")); defer(upd_off); break;
    default:
        upd_say(scr, TR("Y Retry    B Back", "Y Réessayer    B Retour"),
                (upd_pick >= 0 && upd_pick < rel_count && rels[upd_pick].url[0]) ? TR("Couldn't Install", "Échec de l'installation") : TR("Can't Load Releases", "Chargement impossible"),
                tr_catalog_why(upd_err));
        break;
    }
}
static int st_has_update(const catalog_pkg *p);
/* ---- "something new": once per power-on, on the home screen a few seconds after Wi-Fi has an address, a look for a
   newer wup-homebrew (as Software Update looks) and for updates to installed apps (as the App Store looks). Either
   one lights the HOME button (as Nintendo's firmware lights it for news) and says so once; seen (Software Update or
   the App Store opened), it goes. Kept in the hand-off block while apps run (the kernel turns the light off for them) */
static unsigned updates;                           /* WUP_HO_UPD_* */
unsigned ui_updates(void) { return updates; }
static void led_apply(int lv) {
    if (lv < 0) lv = 0; if (lv > 100) lv = 100;
    if (lv == led_last) return;
    led_last = lv;
    hw_home_led(lv);
}
static void home_led(void) {
    if (stack[depth] == diag_screen) return;        /* (Hardware Test drives LED manually) */
    if (pcu_led_on) { led_apply(80); return; }      /* (PC firmware flash: always visible) */
    if (M.cfg.led_off) { led_apply(0); return; }
    int low_bat = M.power.percent >= 0 && M.power.percent <= 15 && !M.power.ac && !M.power.charging;
    if (low_bat) {
        int pulse = ((lv_tick_get() / 1200) & 1) ? 45 : 0;
        led_apply(pulse);
        return;
    }
    if (updates & (WUP_HO_UPD_MENU | WUP_HO_UPD_APPS)) { led_apply(50); return; }
    if (dbgsrv_active() || ftpd_connected() || stack[depth] == netloader_screen) { led_apply(25); return; }
    if (screen_asleep) { led_apply(8); return; }
    led_apply(0);
}
static volatile unsigned news_found;
static void news_work(void) {                      /* (bg, quiet) */
    catalog_idle = NULL;
    static release_t r;
    unsigned f = 0;
    if (!release_check(&r) && r.url[0] && version_newer(r.version, MENU_VERSION)) f |= WUP_HO_UPD_MENU;
    if (!catalog_load())
        for (int i = 0; i < catalog_count; i++)
            if (!catalog_system(&catalog[i]) && st_has_update(&catalog[i])) { f |= WUP_HO_UPD_APPS; break; }
    news_found = f;
}
static void news_done(void) {
    updates |= news_found;
    home_led();
    unsigned u = updates & (WUP_HO_UPD_MENU | WUP_HO_UPD_APPS);
    if (u) wup_notice_icon(LV_SYMBOL_DOWNLOAD,
        u == WUP_HO_UPD_MENU ? TR("Software Update Available", "Mise à jour système disponible")
      : u == WUP_HO_UPD_APPS ? TR("App Updates Available", "Mises à jour d'apps disponibles")
                             : TR("Updates Available", "Mises à jour disponibles"));
}
static void news_check(void) { updates |= WUP_HO_UPD_CHECKED; job_start(news_work, news_done, 1); }
static void seen(unsigned bit) { if (updates & bit) { updates &= ~bit; home_led(); } }
static void on_update(lv_event_t *e) { (void)e; seen(WUP_HO_UPD_MENU); upd_pick = -1; upd_state = UPD_CHECKING; push(update_screen); }

static int pcw_state;
static void pc_wait_step(void) {
    if (!pcw_title || stack[depth] != pc_wait_screen) return;
    int st = !M.ip[0] ? 1 : dbgsrv_active() ? 3 : 2;
    if (st == pcw_state) return;
    pcw_state = st;
    if (st == 1) {
        lv_obj_add_flag(pcw_spin, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(pcw_title, TR("Wi-Fi Not Connected", "Wi-Fi non connecté"));
        lv_label_set_text(pcw_sub, TR("Join a network in Settings.", "Rejoignez un réseau dans Réglages."));
        lv_obj_remove_flag(pcw_sub, LV_OBJ_FLAG_HIDDEN);
    } else if (st == 3) {
        lv_obj_remove_flag(pcw_spin, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(pcw_title, TR("WUP Manager Connected", "WUP Manager connecté"));
        lv_label_set_text(pcw_sub, M.ip);
        lv_obj_remove_flag(pcw_sub, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_remove_flag(pcw_spin, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(pcw_title, TR("Ready for WUP Manager", "Prêt pour WUP Manager"));
        lv_label_set_text(pcw_sub, M.ip);
        lv_obj_remove_flag(pcw_sub, LV_OBJ_FLAG_HIDDEN);
    }
}
static void pc_wait_screen(lv_obj_t *scr) {
    pcw_state = 0;
    lv_obj_t *l = page(scr, TR("PC Update", "Mise à jour via PC"), TR("B Back", "B Retour"));
    pcw_title = busy(l, "", "", &pcw_sub, &pcw_spin);
    lv_obj_t *n = lv_label_create(l);
    lv_label_set_text(n, TR("Open WUP Manager on your PC to send a firmware update. Port closes when you leave.",
                            "Ouvrez WUP Manager sur votre PC pour envoyer la mise à jour. Le port se referme en quittant."));
    lv_obj_set_width(n, 640); lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(n, &inter_16, 0); lv_obj_set_style_text_opa(n, LV_OPA_50, 0);
    lv_obj_set_style_margin_top(n, 16, 0);
    pc_wait_step();
}

/* ---- PC Update (Developer Mode / Wi-Fi flash via tools/install.py): shown automatically when a flash update starts */
static void on_pcu_poweroff(lv_event_t *e) { (void)e; sound_click(); ui_haptic(); wup_power_off(); }
static void pcu_set_led(int on) {
    if (on == pcu_led_on) return;
    pcu_led_on = on;
    home_led();
}
static void pcu_paint(const dbg_upd_t *u) {
    if (!pcu_title) return;
    const char *ttl = "";
    switch (u->phase) {
    case DBG_UPD_PREPARE: ttl = TR("Preparing Update\xE2\x80\xA6", "Préparation de la mise à jour\xE2\x80\xA6"); break;
    case DBG_UPD_WRITE:   ttl = TR("Installing Firmware\xE2\x80\xA6", "Installation du firmware\xE2\x80\xA6"); break;
    case DBG_UPD_VERIFY:  ttl = TR("Verifying Flash\xE2\x80\xA6", "Vérification de la flash\xE2\x80\xA6"); break;
    case DBG_UPD_DONE:    ttl = TR("Update Complete", "Mise à jour terminée"); break;
    case DBG_UPD_ERROR:   ttl = TR("Update Interrupted", "Mise à jour interrompue"); break;
    default: break;
    }
    if (strcmp(lv_label_get_text(pcu_title), ttl)) lv_label_set_text(pcu_title, ttl);
    if (u->phase == DBG_UPD_PREPARE || u->phase == DBG_UPD_WRITE || u->phase == DBG_UPD_VERIFY) {
        char d[80]; d[0] = 0;
        if (u->total > 0) {
            int pct = (int)((uint64_t)u->done * 100 / u->total);
            if (pct > 100) pct = 100;
            if (pcu_bar) { lv_obj_remove_flag(pcu_bar, LV_OBJ_FLAG_HIDDEN); lv_bar_set_value(pcu_bar, pct, LV_ANIM_OFF); }
            if (u->addr) snprintf(d, sizeof d, TR("%u / %u sectors (%d%%)  \xE2\x80\xA2  0x%06x", "%u / %u secteurs (%d %%)  \xE2\x80\xA2  0x%06x"),
                                  (unsigned)u->done, (unsigned)u->total, pct, (unsigned)u->addr);
            else snprintf(d, sizeof d, TR("%u / %u sectors (%d%%)", "%u / %u secteurs (%d %%)"),
                          (unsigned)u->done, (unsigned)u->total, pct);
        } else {
            if (pcu_bar) lv_obj_add_flag(pcu_bar, LV_OBJ_FLAG_HIDDEN);
            if (u->done > 0) snprintf(d, sizeof d, TR("%u sectors written  \xE2\x80\xA2  0x%06x", "%u secteurs écrits  \xE2\x80\xA2  0x%06x"),
                                      (unsigned)u->done, (unsigned)u->addr);
        }
        if (pcu_detail) {
            if (strcmp(lv_label_get_text(pcu_detail), d)) lv_label_set_text(pcu_detail, d);
            if (d[0]) lv_obj_remove_flag(pcu_detail, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(pcu_detail, LV_OBJ_FLAG_HIDDEN);
        }
    }
}
static void pc_upd_screen(lv_obj_t *scr) {
    const dbg_upd_t *u = dbgsrv_update();
    pcu_phase = u->phase; pcu_seq = u->seq;
    int active = u->phase == DBG_UPD_PREPARE || u->phase == DBG_UPD_WRITE || u->phase == DBG_UPD_VERIFY;
    int done = u->phase == DBG_UPD_DONE;
    const char *hints = active ? "" : done ? TR("B Stay    A Power Off", "B Rester    A Éteindre") : TR("B Back", "B Retour");
    lv_obj_t *l = page(scr, TR("PC Update", "Mise à jour via PC"), hints);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_SCROLLABLE);
    centred(l);
    lv_obj_set_style_pad_row(l, 12, 0);
    if (active) {
        spinner(l);
        pcu_spin = lv_obj_get_child(l, -1);
        lv_obj_set_style_margin_bottom(pcu_spin, 6, 0);
    } else {
        lv_obj_t *badge = lv_obj_create(l);
        lv_obj_remove_style_all(badge); lv_obj_remove_flag(badge, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(badge, 60, 60); lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(badge, lv_palette_main(done ? LV_PALETTE_GREEN : LV_PALETTE_RED), 0);
        lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
        pcu_ico = lv_label_create(badge);
        lv_label_set_text(pcu_ico, done ? LV_SYMBOL_OK : LV_SYMBOL_WARNING);
        lv_obj_set_style_text_font(pcu_ico, &inter_24, 0);
        lv_obj_set_style_text_color(pcu_ico, lv_color_white(), 0);
        lv_obj_center(pcu_ico);
    }
    pcu_title = lv_label_create(l);
    lv_obj_set_style_text_font(pcu_title, &inter_24, 0);
    lv_label_set_text(pcu_title, "");
    pcu_sub = lv_label_create(l);
    lv_obj_set_style_text_opa(pcu_sub, LV_OPA_70, 0);
    if (active) lv_label_set_text(pcu_sub, TR("Don't turn off the GamePad.", "N'éteignez pas le GamePad."));
    else if (done) {
        pcu_done_ms = lv_tick_get(); pcu_countdown_sec = 3;
        char s[64]; snprintf(s, sizeof s, TR("Powering off in %d s\xE2\x80\xA6", "Extinction automatique dans %d s\xE2\x80\xA6"), pcu_countdown_sec);
        lv_label_set_text(pcu_sub, s);
    } else lv_label_set_text(pcu_sub, TR("Restart the update from your PC before turning off.", "Relancez la mise à jour depuis le PC avant d'éteindre."));
    if (active) {
        pcu_bar = lv_bar_create(l);
        lv_obj_set_size(pcu_bar, 420, 10); lv_bar_set_range(pcu_bar, 0, 100);
        lv_obj_set_style_bg_color(pcu_bar, accent_color(), LV_PART_INDICATOR);
        lv_obj_set_style_margin_top(pcu_bar, 8, 0);
        pcu_detail = lv_label_create(l);
        lv_obj_set_style_text_font(pcu_detail, &inter_16, 0);
        lv_obj_set_style_text_opa(pcu_detail, LV_OPA_60, 0);
        lv_label_set_text(pcu_detail, "");
    } else if (done) {
        if (u->done > 0) {
            char d[64]; snprintf(d, sizeof d, TR("%u sectors updated and verified", "%u secteurs mis à jour et vérifiés"), (unsigned)u->done);
            pcu_detail = lv_label_create(l);
            lv_obj_set_style_text_font(pcu_detail, &inter_16, 0); lv_obj_set_style_text_opa(pcu_detail, LV_OPA_60, 0);
            lv_label_set_text(pcu_detail, d);
        }
        pcu_btn = lv_button_create(l);
        lv_obj_remove_style_all(pcu_btn);
        lv_obj_set_size(pcu_btn, LV_SIZE_CONTENT, 48);
        lv_obj_set_style_pad_hor(pcu_btn, 28, 0); lv_obj_set_style_radius(pcu_btn, 14, 0);
        lv_obj_set_style_margin_top(pcu_btn, 14, 0);
        lv_obj_set_style_bg_color(pcu_btn, lv_palette_main(LV_PALETTE_RED), 0);
        lv_obj_set_style_bg_opa(pcu_btn, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_opa(pcu_btn, LV_OPA_80, LV_STATE_PRESSED);
        lv_obj_t *bl = lv_label_create(pcu_btn);
        lv_label_set_text(bl, TR(LV_SYMBOL_POWER "  Power Off GamePad", LV_SYMBOL_POWER "  Éteindre le GamePad"));
        lv_obj_set_style_text_color(bl, lv_color_white(), 0);
        lv_obj_center(bl);
        lv_obj_add_event_cb(pcu_btn, on_pcu_poweroff, LV_EVENT_CLICKED, NULL);
    }
    pcu_paint(u);
}
static void pc_upd_step(unsigned *pressed) {
    const dbg_upd_t *u = dbgsrv_update();
    if (u->phase == DBG_UPD_IDLE) {
        pcu_set_led(0);
        return;
    }
    int active = u->phase == DBG_UPD_PREPARE || u->phase == DBG_UPD_WRITE || u->phase == DBG_UPD_VERIFY;
    pcu_set_led(active);
    if (stack[depth] != pc_upd_screen) {
        if (wup_alert_shown()) wup_alert_close();
        if (depth < 7) { stack[++depth] = pc_upd_screen; focus_at[depth] = 0; going = 2; }
        else stack[depth] = pc_upd_screen;
        show();
        if (u->phase == DBG_UPD_DONE) pcu_sound_pending = 1;
        return;
    }
    if (u->seq != pcu_seq) {
        dbg_upd_phase_t was = pcu_phase;
        int was_active = was == DBG_UPD_PREPARE || was == DBG_UPD_WRITE || was == DBG_UPD_VERIFY;
        if (was_active != active || (!active && u->phase != was)) {
            show();
            if (u->phase == DBG_UPD_DONE) pcu_sound_pending = 1;
            return;
        }
        pcu_phase = u->phase; pcu_seq = u->seq;
        pcu_paint(u);
    }
    if (active) {
        *pressed = 0;                                  /* (flashing: ignore all buttons) */
        return;
    }
    if (pcu_sound_pending && !dbgsrv_active()) { pcu_sound_pending = 0; sound_note(1); }
    if (u->phase == DBG_UPD_DONE) {
        if (*pressed & WUP_B) {
            *pressed = 0;
            dbgsrv_update_clear();
            pop();
            return;
        }
        uint32_t el = lv_tick_elaps(pcu_done_ms);
        if (el >= 3000) { wup_power_off(); return; }
        int rem = 3 - (int)(el / 1000);
        if (rem < 1) rem = 1;
        if (rem != pcu_countdown_sec && pcu_sub) {
            pcu_countdown_sec = rem;
            char s[64]; snprintf(s, sizeof s, TR("Powering off in %d s\xE2\x80\xA6", "Extinction automatique dans %d s\xE2\x80\xA6"), rem);
            lv_label_set_text(pcu_sub, s);
        }
    } else if (u->phase == DBG_UPD_ERROR) {
        if (*pressed & WUP_B) {
            *pressed = 0;
            dbgsrv_update_clear();
            pop();
            return;
        }
    }
}

static void reset_screen(lv_obj_t *scr) {
    lv_obj_t *l = page(scr, TR("Reset", "Réinitialiser"), TR("B Back    A Select", "B Retour    A Choisir"));
    row(l, LV_SYMBOL_TRASH, TR("Erase All Content and Settings", "Effacer contenus et réglages"), NULL, on_erase, NULL);
    note(l, TR("Apps, their data, Wi-Fi and all settings are erased. wup-homebrew itself stays.", "Les apps, données, Wi-Fi et réglages sont effacés. wup-homebrew reste installé."));
}

/* ---- PC Stream shortcut (-): launches the dedicated PC Stream .wup app directly (saving 96 KB inside the menu),
   or invites the user to install it from + Store if not installed yet. */
static void store_open(void);
static void stream_open(void) {
    static const char *const CANDS[] = { "/apps/pc_stream/pc_stream.wup", "/apps/pc_stream.wup" };
    const char *found = NULL;
    for (int i = 0; i < apps_count; i++) {
        if (strstr(apps_list[i].path, "pc_stream.wup") || strcmp(apps_list[i].name, "PC Stream") == 0) {
            found = apps_list[i].path;
            break;
        }
    }
    if (!found) {
        for (int i = 0; i < 2; i++) {
            if (fs_filesize(CANDS[i]) > 0) { found = CANDS[i]; break; }
        }
    }
    if (!found) {
        wup_alert(TR("PC Stream Not Installed", "PC Stream non installé"),
                  TR("Install the dedicated PC Stream app from + Store (Utilities) or via WUP Manager.exe.",
                     "Installez l'application dédiée PC Stream depuis le + Store (dossier Utilities) ou WUP Manager.exe."),
                  TR("Open + Store", "Ouvrir + Store"), TR("Cancel", "Fermer"), store_open, 0);
        return;
    }
    const char *err = menu_start(found);
    if (err) wup_alert(TR("PC Stream Can't Be Opened", "Impossible d'ouvrir PC Stream"), err, "OK", NULL, NULL, 0);
}

/* ---- TV Remote Pro shortcut (TV): launches the dedicated TV Remote Pro .wup app directly (saving ~25 KB inside the menu),
   or invites the user to install it from + Store if not installed yet. */
static void remote_open(void) {
    static const char *const CANDS[] = { "/apps/tv_remote_pro/tv_remote_pro.wup", "/apps/tv_remote_pro.wup" };
    const char *found = NULL;
    for (int i = 0; i < apps_count; i++) {
        if (strstr(apps_list[i].path, "tv_remote_pro.wup") || strcmp(apps_list[i].name, "TV Remote Pro") == 0) {
            found = apps_list[i].path;
            break;
        }
    }
    if (!found) {
        for (int i = 0; i < 2; i++) {
            if (fs_filesize(CANDS[i]) > 0) { found = CANDS[i]; break; }
        }
    }
    if (!found) {
        wup_alert(TR("TV Remote Pro Not Installed", "TV Remote Pro non installé"),
                  TR("Install the dedicated TV Remote Pro app from + Store (Utilities) or via WUP Manager.exe.",
                     "Installez l'application dédiée TV Remote Pro depuis le + Store (dossier Utilities) ou WUP Manager.exe."),
                  TR("Open + Store", "Ouvrir + Store"), TR("Cancel", "Fermer"), store_open, 0);
        return;
    }
    const char *err = menu_start(found);
    if (err) wup_alert(TR("TV Remote Pro Can't Be Opened", "Impossible d'ouvrir TV Remote Pro"), err, "OK", NULL, NULL, 0);
}

/* ---- the Netloader: an app sent from a computer (tools/wuplink.py). One thing in the middle of the screen: a
   symbol, a line saying what is happening, a smaller one below it, and the bar while an app arrives. */
static lv_obj_t *nl_icon, *nl_title, *nl_sub, *nl_bar;
static int nl_state;
static void nl_show(int spin, const char *title, const char *sub, int bar) {   /* spin: waiting or receiving */
    if (spin) lv_obj_remove_flag(nl_icon, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(nl_icon, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(nl_title, title); lv_label_set_text(nl_sub, sub);
    if (bar) lv_obj_remove_flag(nl_bar, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(nl_bar, LV_OBJ_FLAG_HIDDEN);
    if (sub[0]) lv_obj_remove_flag(nl_sub, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(nl_sub, LV_OBJ_FLAG_HIDDEN);
}
static void nl_waiting(void) {
#ifdef MENU_PREVIEW
    strcpy(M.ip, "192.168.4.104");
#endif
    nl_show(1, TR("Ready to Receive", "Prêt à recevoir"), M.ip, 0);
#ifdef MENU_PREVIEW_RX                             /* (a picture of an app arriving) */
    nl_show(1, TR("Receiving\xE2\x80\xA6", "Réception\xE2\x80\xA6"), "", 1); lv_bar_set_value(nl_bar, 62, LV_ANIM_OFF);
#endif
}
static void netloader_screen(lv_obj_t *scr) {
    lv_obj_t *l = page(scr, "Netloader", TR("B Back", "B Retour"));
    nl_title = busy(l, "", "", &nl_sub, &nl_icon);    /* (as Wi-Fi's search: the spinner, a title, a line) */
    nl_bar = lv_bar_create(l); lv_obj_set_size(nl_bar, 360, 8); lv_obj_set_style_margin_top(nl_bar, 14, 0);
    nl_state = -1;
#ifndef MENU_PREVIEW
    if (!M.ip[0]) { nl_show(0, TR("Wi-Fi Not Connected", "Wi-Fi non connecté"), TR("Join a network in Settings.", "Rejoignez un réseau dans Réglages."), 0); return; }
    if (wuplink_open()) { nl_show(0, TR("Netloader Not Available", "Netloader indisponible"), "", 0); return; }
#endif
    nl_waiting();
}
/* An app has arrived: it is kept in /apps and started at once, and after it the menu opens at home. Anything that
   goes wrong (no room, a damaged transfer, not an app) just closes the Netloader: the sender's side says why. */
static void nl_leave(void) { if (stack[depth] == netloader_screen) { wuplink_close(); nl_title = 0; pop(); } }
static void nl_log(const char *why) { wup_log("[menu] netloader: "); wup_log(why); wup_log("\n"); }   /* (the UART log has it) */
static void nl_failed(const char *why) { nl_log(why); nl_leave(); wup_alert(TR("Couldn't Receive the App", "Réception impossible"), why, "OK", NULL, NULL, 0); }
static void nl_finish(void) { const char *err = menu_install_received(1); if (err) nl_failed(err); }
static void netloader_step(void) {
    const wup_status_t *s = wuplink_status();
    if (!nl_title || s->state == WUP_OFF) return;
    if (s->state == WUP_RECEIVING) {
        if (nl_state != WUP_RECEIVING) nl_show(1, TR("Receiving\xE2\x80\xA6", "Réception\xE2\x80\xA6"), "", 1);
        lv_bar_set_value(nl_bar, s->total ? (int32_t)((uint64_t)s->done * 100 / s->total) : 0, LV_ANIM_OFF);
    } else if (s->state == WUP_READY && nl_state != WUP_READY) defer(nl_finish);
    else if (s->state == WUP_ERROR) { nl_failed(s->error ? s->error : TR("The transfer stopped.", "Le transfert s'est arrêté.")); return; }
    else if (s->state == WUP_WAITING && nl_state != WUP_WAITING) nl_waiting();
    nl_state = s->state;
}

/* ---- App Store: the apps of every repository (common/catalog.c), opened with + at home: a list, each opening the
   app's page (Install, Update, Remove; developer, version, repository). Y: Repositories,
   the project's own and the person's (added by address) */
static int st_loaded, st_err, st_pick, st_working, st_removing, st_act_err;
static int st_folder = -1, st_icons_folder = -2;
static const void *st_img[CATALOG_MAX];            /* each app's icon, made once per folder (wup_icon_rounded_src) */
static lv_obj_t *st_bar;
static void st_progress(int pct) { job_pct = pct; }   /* (bg: the bar is set on the screen's thread, ui_step) */
static char st_icon_path[CATALOG_MAX][96];         /* (the icons fetched by the work; made into images after it, here) */
static int st_has_update(const catalog_pkg *p) { return p->installed[0] && version_newer(p->version, p->installed); }
static void home_icons_free(void);
static void st_icons_free(void) {
    for (int i = 0; i < CATALOG_MAX; i++) { wup_icon_free(st_img[i]); st_img[i] = 0; }
    st_icons_folder = -2;
}
/* Shared 3x3 folder card used on both Homebrew Menu (Folders view) and + Store */
static lv_obj_t *make_folder_card(lv_obj_t *parent, int fid, int count, int upd_count, lv_event_cb_t cb, void *ud) {
    const folder_info_t *fi = folder_info(fid);
    lv_color_t fc = lv_color_hex(fi->color);
    lv_color_t card_bg = lv_color_hex(M.cfg.light ? 0xf1f3f4 : 0x22252a);
    static const lv_style_selector_t sel[] = { LV_STATE_FOCUS_KEY, LV_STATE_FOCUSED, LV_STATE_PRESSED };

    lv_obj_t *tile = lv_button_create(parent);
    lv_obj_remove_style_all(tile);
    lv_obj_set_size(tile, 258, 106);
    lv_obj_set_style_radius(tile, 18, 0);
    lv_obj_set_style_bg_color(tile, card_bg, 0); lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(tile, 2, 0);
    lv_obj_set_style_border_color(tile, fc, 0); lv_obj_set_style_border_opa(tile, LV_OPA_40, 0);
    lv_obj_set_style_pad_all(tile, 10, 0); lv_obj_set_style_pad_row(tile, 6, 0);
    lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_text_color(tile, M.cfg.light ? lv_color_hex(0x202124) : lv_color_hex(0xf2f2f2), 0);
    for (unsigned j = 0; j < 3; j++) {
        lv_obj_set_style_bg_color(tile, fc, sel[j]);
        lv_obj_set_style_border_color(tile, lv_color_white(), sel[j]);
        lv_obj_set_style_border_opa(tile, LV_OPA_90, sel[j]);
        lv_obj_set_style_text_color(tile, lv_color_white(), sel[j]);
    }

    /* Colored icon pill */
    lv_obj_t *ib = lv_obj_create(tile);
    lv_obj_remove_style_all(ib); lv_obj_remove_flag(ib, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(ib, 42, 42); lv_obj_set_style_radius(ib, 12, 0);
    lv_obj_set_style_bg_color(ib, fc, 0); lv_obj_set_style_bg_opa(ib, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ib, 2, 0); lv_obj_set_style_border_color(ib, lv_color_white(), 0); lv_obj_set_style_border_opa(ib, LV_OPA_40, 0);
    lv_obj_t *ic = lv_label_create(ib);
    lv_label_set_text(ic, fi->symbol); lv_obj_set_style_text_font(ic, &inter_24, 0);
    lv_obj_set_style_text_color(ic, lv_color_white(), 0); lv_obj_center(ic);

    /* Folder title */
    lv_obj_t *nm = lv_label_create(tile);
    lv_label_set_text(nm, fi->name); lv_obj_set_width(nm, LV_PCT(100));
    lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(nm, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(nm, &inter_20, 0);

    /* Top-right colored circular count badge */
    lv_obj_t *bdg = lv_obj_create(tile);
    lv_obj_remove_style_all(bdg); lv_obj_remove_flag(bdg, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(bdg, LV_OBJ_FLAG_FLOATING);
    lv_obj_set_size(bdg, LV_SIZE_CONTENT, 30); lv_obj_set_style_min_width(bdg, 30, 0);
    lv_obj_set_style_radius(bdg, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_pad_hor(bdg, 7, 0);
    lv_obj_set_style_bg_color(bdg, fc, 0);
    lv_obj_set_style_bg_opa(bdg, count > 0 ? LV_OPA_COVER : LV_OPA_60, 0);
    lv_obj_set_style_border_width(bdg, 2, 0);
    lv_obj_set_style_border_color(bdg, lv_color_white(), 0);
    lv_obj_set_style_border_opa(bdg, LV_OPA_90, 0);
    lv_obj_set_flex_flow(bdg, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bdg, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(bdg, LV_ALIGN_TOP_RIGHT, 2, -2);
    char cnt[12]; snprintf(cnt, sizeof cnt, "%d", count);
    lv_obj_t *cl = lv_label_create(bdg);
    lv_label_set_text(cl, cnt); lv_obj_set_style_text_font(cl, &inter_16, 0);
    lv_obj_set_style_text_color(cl, lv_color_white(), 0);

    if (upd_count > 0) {
        lv_obj_t *ub = lv_obj_create(tile);
        lv_obj_remove_style_all(ub); lv_obj_remove_flag(ub, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(ub, LV_OBJ_FLAG_FLOATING);
        lv_obj_set_size(ub, LV_SIZE_CONTENT, 22); lv_obj_set_style_radius(ub, 8, 0);
        lv_obj_set_style_pad_hor(ub, 6, 0);
        lv_obj_set_style_bg_color(ub, lv_color_hex(0xf59e0b), 0); lv_obj_set_style_bg_opa(ub, LV_OPA_COVER, 0);
        lv_obj_align(ub, LV_ALIGN_TOP_LEFT, -2, -2);
        lv_obj_t *ul = lv_label_create(ub);
        lv_label_set_text(ul, TR("UPD", "MàJ")); lv_obj_set_style_text_font(ul, &inter_16, 0);
        lv_obj_set_style_text_color(ul, lv_color_white(), 0); lv_obj_center(ul);
    }

    lv_obj_add_event_cb(tile, cb, LV_EVENT_CLICKED, ud);
    return tile;
}
static void st_load_work(void) {                   /* (bg: fast repo.json fetch only; icons load per folder) */
    catalog_idle = NULL;
    memset(st_icon_path, 0, sizeof st_icon_path);
    st_err = catalog_load();
}
static void st_load_done(void) {
    st_icons_free();
    lv_image_cache_drop(NULL);
    st_loaded = 1; show();
}
static void st_load(void) {
    st_icons_free();
    home_icons_free();                             /* (free home's icons so the 128 KB job stack + Store icons fit easily in heap) */
    lv_image_cache_drop(NULL);
    bg(st_load_work, st_load_done);
}
static void st_folder_icons_work(void) {           /* (bg: fetch only icons needed for st_folder) */
    catalog_idle = NULL;
    for (int i = 0; i < catalog_count && i < CATALOG_MAX; i++) {
        if (catalog_system(&catalog[i])) continue;
        if (st_folder >= 0 && folder_for_pkg(catalog[i].name, catalog[i].title, catalog[i].category, catalog[i].description) != st_folder) continue;
        if (st_icon_path[i][0]) continue;
        const char *ic = catalog_icon(&catalog[i]);
        if (ic) snprintf(st_icon_path[i], sizeof st_icon_path[i], "%s", ic);
    }
}
#define ST_ICONS_MAX 20                            /* max decoded 64x64 Store icons in RAM at once (20 * 12 KB = 240 KB) */
static void st_folder_icons_done(void) {
    lv_image_cache_drop(NULL);
    int loaded = 0;
    for (int i = 0; i < catalog_count && i < CATALOG_MAX; i++) {
        if (catalog_system(&catalog[i])) continue;
        if (st_folder >= 0 && folder_for_pkg(catalog[i].name, catalog[i].title, catalog[i].category, catalog[i].description) != st_folder) continue;
        if (st_icon_path[i][0] && !st_img[i] && loaded < ST_ICONS_MAX) {
            st_img[i] = wup_icon_rounded_src(st_icon_path[i], 0xffffff);
            if (st_img[i]) loaded++;
        }
    }
    st_icons_folder = st_folder;
    show();
}
static void st_folder_icons_load(void) {
    st_icons_free();                               /* (free previous folder's icons so the 128 KB job stack + PNG decode always fit in heap) */
    home_icons_free();
    lv_image_cache_drop(NULL);
    bg(st_folder_icons_work, st_folder_icons_done);
}
static void st_act_work(void) {                    /* (bg) */
    catalog_idle = NULL;
    catalog_pkg *p = &catalog[st_pick];
    st_act_err = st_removing ? catalog_remove(p) : catalog_install(p, st_progress);
}
static void st_act_done(void) {
    catalog_pkg *p = &catalog[st_pick];
    st_bar = 0; st_working = 0;
    if (!st_act_err) {
        if (st_removing) p->installed[0] = 0;
        else {
            snprintf(p->installed, sizeof p->installed, "%s", p->version);
            folders_set_slug(p->name, folder_for_pkg(p->name, p->title, p->category, p->description));
        }
        apps_scan();                                   /* (home shows it at once in its folder) */
        show();
        char t[80]; snprintf(t, sizeof t, st_removing ? TR("\"%s\" Removed", "« %s » supprimée") : TR("\"%s\" Installed", "« %s » installée"), p->title);
        wup_notice(t, 1);
        return;
    }
    show();
    wup_alert(st_removing ? TR("Couldn't Remove", "Suppression impossible") : TR("Couldn't Install", "Installation impossible"), tr_catalog_why(st_act_err), "OK", NULL, NULL, 0);
}
static void st_start(int remove) {
    st_removing = remove; st_working = 1; show();
    st_icons_free();                               /* (give Store icons' heap back before the 128 KB install stack + TLS/unzip) */
    home_icons_free();
    lv_image_cache_drop(NULL);
    bg(st_act_work, st_act_done);
}
static void on_st_install(lv_event_t *e) { (void)e; st_start(0); }
static void st_app_screen(lv_obj_t *scr) {
    catalog_pkg *p = &catalog[st_pick];
    if (st_working) {                                  /* (as the other waits: the spinner, a title, the bar) */
        lv_obj_t *w = page(scr, "App Store", "");
        busy(w, st_removing ? TR("Removing\xE2\x80\xA6", "Suppression\xE2\x80\xA6") : TR("Installing\xE2\x80\xA6", "Installation\xE2\x80\xA6"), "", NULL, NULL);
        if (!st_removing) { st_bar = lv_bar_create(w); lv_obj_set_size(st_bar, 360, 8); lv_bar_set_range(st_bar, 0, 100); lv_obj_set_style_margin_top(st_bar, 14, 0); }
        return;
    }
    char t[24];
    lv_obj_t *l = page(scr, p->title, TR("B Back    A Select", "B Retour    A Choisir"));
    if (!p->installed[0]) {
        fmt_size(t, sizeof t, p->filesize_kb);
        row(l, LV_SYMBOL_DOWNLOAD, TR("Install", "Installer"), t, on_st_install, NULL);
    } else if (st_has_update(p)) row(l, LV_SYMBOL_DOWNLOAD, TR("Update", "Mettre à jour"), p->version, on_st_install, NULL);
    row(l, LV_SYMBOL_DIRECTORY, TR("Folder", "Dossier"), folder_info(folder_for_pkg(p->name, p->title, p->category, p->description))->name, on_nothing, NULL);
    row(l, NULL, "Version", p->installed[0] ? p->installed : p->version, on_nothing, NULL);
    row(l, NULL, TR("Developer", "Développeur"), p->author[0] ? p->author : "\xE2\x80\x94", on_nothing, NULL);
    row(l, NULL, TR("Repository", "Dépôt"), catalog_repo_name(p->repo), on_nothing, NULL);
    if (p->description[0]) note(l, p->description);
}
static void on_st_app(lv_event_t *e) { st_pick = (int)(intptr_t)lv_event_get_user_data(e); st_working = 0; push(st_app_screen); }
static void on_st_folder(lv_event_t *e) { st_folder = (int)(intptr_t)lv_event_get_user_data(e); push(store_folder_screen); }

static int repo_pick;
static void repo_remove_go(void) { catalog_repo_remove(repo_pick); st_loaded = 0; show(); }
static void repo_remove(int i) {                    /* asked first */
    if (i < 0 || i >= catalog_repos()) return;
    repo_pick = i;
    char t[96]; snprintf(t, sizeof t, TR("Remove \"%s\"?", "Retirer « %s » ?"), catalog_repo_name(repo_pick));
    wup_alert(t, TR("Its apps no longer show in the App Store. Apps already installed stay.", "Ses applications n'apparaîtront plus dans l'App Store. Les apps déjà installées restent."), TR("Remove", "Retirer"), TR("Cancel", "Annuler"), repo_remove_go, 0);   /* (nothing is deleted: not red) */
}
static void on_repo(lv_event_t *e) { repo_remove((int)(intptr_t)lv_event_get_user_data(e)); }
static void repo_add_done(void) {
    int r = catalog_repo_add(kb_text);
    memset(kb_text, 0, sizeof kb_text);
    pop();
    if (r == 0) { st_loaded = 0; wup_notice(TR("Repository Added", "Dépôt ajouté"), 1); }
    else wup_alert(TR("Couldn't Add the Repository", "Ajout du dépôt impossible"),
                   r == -2 ? TR("It's in the list already.", "Ce dépôt est déjà dans la liste.")
                 : r == -3 ? TR("There can be 8 repositories at most.", "Vous pouvez ajouter 8 dépôts au maximum.")
                           : TR("Enter its https:// address.", "Saisissez son adresse https://."), "OK", NULL, NULL, 0);
}
static void on_repo_add(lv_event_t *e) { (void)e; ask_text(TR("Enter the repository's address", "Adresse du dépôt"), "https://", 4, 150, 0, repo_add_done); }
static void repos_screen(lv_obj_t *scr) {
    lv_obj_t *l = page(scr, TR("Repositories", "Dépôts"), catalog_repos() ? TR("X Remove    B Back    A Select", "X Retirer    B Retour    A Choisir") : TR("B Back    A Select", "B Retour    A Choisir"));
    for (int i = 0; i < catalog_repos(); i++)
        row(l, WUP_SYMBOL_GLOBE, catalog_repo_name(i), (catalog_repo_failed >> i & 1) ? TR("Not Reachable", "Inaccessible") : NULL, on_repo, (void *)(intptr_t)i);
    row(l, LV_SYMBOL_PLUS, TR("Add Repository\xE2\x80\xA6", "Ajouter un dépôt\xE2\x80\xA6"), NULL, on_repo_add, NULL);
    note(l, TR("Apps from these repositories appear in the App Store.", "Les applications de ces dépôts apparaissent dans l'App Store."));
}
static void store_folder_screen(lv_obj_t *scr) {
    char ttl[64];
    int n = 0;
    for (int i = 0; i < catalog_count; i++) {
        if (catalog_system(&catalog[i])) continue;
        if (st_folder >= 0 && folder_for_pkg(catalog[i].name, catalog[i].title, catalog[i].category, catalog[i].description) != st_folder) continue;
        n++;
    }
    if (st_folder >= 0) snprintf(ttl, sizeof ttl, "Store \xE2\x80\xA2 %s (%d)", folder_info(st_folder)->name, n);
    else snprintf(ttl, sizeof ttl, TR("App Store \xE2\x80\xA2 All (%d)", "App Store \xE2\x80\xA2 Toutes (%d)"), n);

    if (n > 0 && st_icons_folder != st_folder) {
        busy(page(scr, ttl, ""), TR("Loading icons\xE2\x80\xA6", "Chargement des icônes\xE2\x80\xA6"), "", NULL, NULL);
        defer(st_folder_icons_load);
        return;
    }
    lv_obj_t *l = page(scr, ttl, n ? TR("Y Repositories    B Back    A Open", "Y Dépôts    B Retour    A Ouvrir") : TR("Y Repositories    B Back", "Y Dépôts    B Retour"));
    if (!n) {
        lv_obj_t *s1, *sp;
        busy(l, TR("Empty Folder", "Dossier vide"), TR("No apps available in this folder yet.", "Aucune application dans ce dossier pour le moment."), &s1, &sp);
        lv_obj_add_flag(sp, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    for (int i = 0; i < catalog_count; i++) {
        const catalog_pkg *p = &catalog[i];
        if (catalog_system(p)) continue;
        if (st_folder >= 0 && folder_for_pkg(p->name, p->title, p->category, p->description) != st_folder) continue;
        app_row(l, st_img[i] ? st_img[i] : LV_SYMBOL_FILE, p->title, p->description, st_has_update(p) ? TR("Update", "MàJ") : p->installed[0] ? TR("Installed", "Installée") : NULL, on_st_app, (void *)(intptr_t)i);
    }
}
static void store_screen(lv_obj_t *scr) {
#ifndef MENU_PREVIEW
    if (!M.ip[0]) {                                    /* (no network: nothing to wait for) */
        lv_obj_t *s1, *sp; busy(page(scr, "App Store", TR("B Back", "B Retour")), TR("Wi-Fi Not Connected", "Wi-Fi non connecté"), TR("Join a network in Settings.", "Rejoignez un réseau dans Réglages."), &s1, &sp);
        lv_obj_add_flag(sp, LV_OBJ_FLAG_HIDDEN); return;
    }
#endif
    if (!st_loaded) { busy(page(scr, "App Store", ""), TR("Loading\xE2\x80\xA6", "Chargement\xE2\x80\xA6"), "", NULL, NULL); defer(st_load); return; }
    int n = 0, cnt[FOLDERS_COUNT] = { 0 }, upd[FOLDERS_COUNT] = { 0 };
    for (int i = 0; !st_err && i < catalog_count; i++) {
        if (catalog_system(&catalog[i])) continue;
        int f = folder_for_pkg(catalog[i].name, catalog[i].title, catalog[i].category, catalog[i].description);
        cnt[f]++; n++;
        if (st_has_update(&catalog[i])) upd[f]++;
    }
    lv_obj_t *l = page(scr, "App Store", n ? TR("L All    Y Repositories    B Back    A Open", "L Toutes    Y Dépôts    B Retour    A Ouvrir") : TR("Y Repositories    B Back", "Y Dépôts    B Retour"));
    if (st_err || !n) {
        lv_obj_t *s1, *sp;
        busy(l, st_err ? TR("Can't Load Apps", "Chargement impossible") : TR("No Apps", "Aucune application"), st_err ? tr_catalog_why(st_err) : TR("Add a repository with Y.", "Ajoutez un dépôt avec Y."), &s1, &sp);
        lv_obj_add_flag(sp, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_set_flex_flow(l, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(l, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_hor(l, 24, 0); lv_obj_set_style_pad_ver(l, 14, 0);
    lv_obj_set_style_pad_column(l, 16, 0); lv_obj_set_style_pad_row(l, 12, 0);
    for (int f = 0; f < FOLDERS_COUNT; f++)
        make_folder_card(l, f, cnt[f], upd[f], on_st_folder, (void *)(intptr_t)f);
}
static void store_open(void) { seen(WUP_HO_UPD_APPS); st_loaded = 0; st_icons_folder = -2; push(store_screen); }

/* ---- home: the installed apps */
#define ICONS 24                                   /* icons kept in memory (12 KB each); slot-by-path cache */
static const void *icon[ICONS];
static char icon_of[ICONS][96];
static int icon_next;
static int home_folder;
static int pick_folder_app = -1;
static void home_icons_free(void) {
    for (int i = 0; i < ICONS; i++) { wup_icon_free(icon[i]); icon[i] = 0; icon_of[i][0] = 0; }
    icon_next = 0;
}
static const void *home_icon_for(int app_idx) {
    if (app_idx < 0 || app_idx >= apps_count) return NULL;
    const app_entry_t *a = &apps_list[app_idx];
    if (!a->icon_off) return NULL;
    for (int s = 0; s < ICONS; s++)
        if (icon[s] && !strcmp(icon_of[s], a->path)) return icon[s];
    int slot = -1;
    for (int s = 0; s < ICONS; s++) if (!icon[s]) { slot = s; break; }
    if (slot < 0) {
        slot = icon_next++ % ICONS;
        wup_icon_free(icon[slot]); icon[slot] = 0; icon_of[slot][0] = 0;
    }
    uint16_t *px = malloc(WUP_ICON * WUP_ICON * 2);
    if (px && apps_load_icon(app_idx, px) && (icon[slot] = wup_icon_rounded(px)))
        snprintf(icon_of[slot], sizeof icon_of[slot], "%s", a->path);
    free(px);
    return icon[slot];
}
static int last_app_index(void) {
    if (!M.last_app[0]) return -1;
    for (int i = 0; i < apps_count; i++) if (!strcmp(apps_list[i].path, M.last_app)) return i;
    return -1;
}
static void launch_app_idx(int idx) {
    if (idx < 0 || idx >= apps_count) return;
    home_sel = idx;
    job_wait();                                    /* (the look for updates, if it is still going: it uses the storage) */
    const char *err = menu_start(apps_list[idx].path);
    if (!err) for (int t = 0; t < 30; t += 10) wup_lvgl_run(10);      /* (the click heard before the menu goes) */
    if (err) { static char t[72]; snprintf(t, sizeof t, TR("\"%s\" Can't Be Opened", "Impossible d'ouvrir « %s »"), apps_list[idx].name); wup_alert(t, err, "OK", NULL, NULL, 0); }
}
static void on_app(lv_event_t *e) { launch_app_idx((int)(intptr_t)lv_event_get_user_data(e)); }
static void on_focus(lv_event_t *e) { home_sel = (int)(intptr_t)lv_event_get_user_data(e); }
static void on_home_folder(lv_event_t *e) { home_folder = (int)(intptr_t)lv_event_get_user_data(e); push(home_folder_screen); }
static void on_pick_folder_choice(lv_event_t *e) {
    int fid = (int)(intptr_t)lv_event_get_user_data(e);
    if (pick_folder_app >= 0 && pick_folder_app < apps_count) {
        folders_set_app(apps_list[pick_folder_app].path, fid);
        char t[80]; snprintf(t, sizeof t, TR("Moved to \"%s\"", "Déplacée vers « %s »"), folder_info(fid)->name);
        pop();
        wup_notice(t, 1);
    } else pop();
}
static void open_folder_picker(int app_idx) {
    if (app_idx < 0 || app_idx >= apps_count) return;
    pick_folder_app = app_idx;
    push(folder_pick_screen);
}
static void folder_pick_screen(lv_obj_t *scr) {
    char ttl[72];
    int cur = -1;
    if (pick_folder_app >= 0 && pick_folder_app < apps_count) {
        snprintf(ttl, sizeof ttl, TR("Folder: %s", "Dossier : %s"), apps_list[pick_folder_app].name);
        cur = folders_get_app(apps_list[pick_folder_app].path, apps_list[pick_folder_app].name);
    } else snprintf(ttl, sizeof ttl, TR("Choose Folder", "Choisir un dossier"));
    lv_obj_t *l = page(scr, ttl, TR("B Back    A Select", "B Retour    A Choisir"));
    for (int f = 0; f < FOLDERS_COUNT; f++) {
        const folder_info_t *fi = folder_info(f);
        lv_obj_t *r = row(l, fi->symbol, fi->name, f == cur ? TR("Current", "Actuel") : NULL, on_pick_folder_choice, (void *)(intptr_t)f);
        lv_obj_t *dot = lv_obj_create(r);
        lv_obj_remove_style_all(dot); lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(dot, 14, 14); lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(fi->color), 0); lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        if (f == cur) lv_obj_move_to_index(dot, lv_obj_get_child_count(r) - 2);
    }
}
static int home_order[APPS_MAX], home_shown;
static uint32_t home_sz[APPS_MAX];
static int ci_cmp(const char *a, const char *b) {
    while (*a && *b) {
        int ca = (*a >= 'A' && *a <= 'Z') ? *a + 32 : (unsigned char)*a;
        int cb = (*b >= 'A' && *b <= 'Z') ? *b + 32 : (unsigned char)*b;
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}
static void home_build_order_ex(int filter_folder) {
    home_shown = 0;
    for (int i = 0; i < apps_count; i++) {
        if (M.cfg.fav_only && fav_find(apps_list[i].path) < 0) continue;
        if (filter_folder >= 0 && folders_get_app(apps_list[i].path, apps_list[i].name) != filter_folder) continue;
        home_order[home_shown++] = i;
        if (M.cfg.sort_size) { uint32_t a = 0, d = 0; apps_sizes(i, &a, &d); home_sz[i] = (a + d + 1023) / 1024; }
        else home_sz[i] = 0;
    }
    for (int a = 1; a < home_shown; a++) {
        for (int b = a; b > 0; b--) {
            int ia = home_order[b - 1], ib = home_order[b];
            int fa = fav_find(apps_list[ia].path) >= 0, fb = fav_find(apps_list[ib].path) >= 0;
            int swap = 0;
            if (fb != fa) swap = fb > fa;
            else if (M.cfg.sort_size) swap = home_sz[ib] > home_sz[ia];
            else swap = ci_cmp(apps_list[ib].name, apps_list[ia].name) < 0;
            if (!swap) break;
            home_order[b - 1] = ib; home_order[b] = ia;
        }
    }
}
static void home_build_order(void) { home_build_order_ex(-1); }
static lv_obj_t *fav_badge(lv_obj_t *parent) {
    lv_obj_t *b = lv_obj_create(parent);
    lv_obj_remove_style_all(b); lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_size(b, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(b, 8, 0); lv_obj_set_style_bg_color(b, lv_color_hex(0xf59e0b), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(b, 7, 0); lv_obj_set_style_pad_ver(b, 2, 0);
    lv_obj_t *lb = lv_label_create(b);
    lv_label_set_text(lb, "FAV"); lv_obj_set_style_text_font(lb, &inter_16, 0);
    lv_obj_set_style_text_color(lb, lv_color_white(), 0);
    return b;
}
static void home_render_apps(lv_obj_t *l, int filter_folder) {
    int last_i = filter_folder < 0 ? last_app_index() : -1;
    if (M.cfg.grid) {
        lv_obj_set_flex_flow(l, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_flex_align(l, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_all(l, 24, 0);
        lv_obj_set_style_pad_column(l, 20, 0);
        lv_obj_set_style_pad_row(l, 20, 0);
        lv_color_t card_bg = lv_color_hex(M.cfg.light ? 0xf1f3f4 : 0x22252a);
        lv_color_t ac = accent_color();
        static const lv_style_selector_t sel[] = { LV_STATE_FOCUS_KEY, LV_STATE_FOCUSED, LV_STATE_PRESSED };
        if (last_i >= 0) {
            lv_obj_t *rb = lv_button_create(l);
            lv_obj_remove_style_all(rb);
            lv_obj_set_size(rb, 802, 46);
            lv_obj_set_style_radius(rb, 14, 0);
            lv_obj_set_style_bg_color(rb, card_bg, 0); lv_obj_set_style_bg_opa(rb, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(rb, 2, 0); lv_obj_set_style_border_color(rb, ac, 0); lv_obj_set_style_border_opa(rb, LV_OPA_50, 0);
            lv_obj_set_style_pad_hor(rb, 18, 0); lv_obj_set_style_pad_column(rb, 12, 0);
            lv_obj_set_flex_flow(rb, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(rb, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_text_color(rb, M.cfg.light ? lv_color_hex(0x202124) : lv_color_hex(0xf2f2f2), 0);
            for (unsigned j = 0; j < 3; j++) { lv_obj_set_style_bg_color(rb, ac, sel[j]); lv_obj_set_style_text_color(rb, lv_color_white(), sel[j]); }
            lv_obj_t *ic = lv_label_create(rb); lv_label_set_text(ic, WUP_SYMBOL_CLOCK); lv_obj_set_style_text_color(ic, ac, 0);
            char rt[72]; snprintf(rt, sizeof rt, "%s : %s", TR("Resume", "Reprendre"), apps_list[last_i].name);
            lv_obj_t *rl = lv_label_create(rb); lv_label_set_text(rl, rt); lv_obj_set_style_text_font(rl, &inter_20, 0); lv_obj_set_flex_grow(rl, 1);
            lv_obj_t *rm = lv_label_create(rb); lv_label_set_text(rm, TR("LAST", "RÉCENT")); lv_obj_set_style_text_font(rm, &inter_16, 0); lv_obj_set_style_text_opa(rm, LV_OPA_60, 0);
            lv_obj_add_event_cb(rb, on_app, LV_EVENT_CLICKED, (void *)(intptr_t)last_i);
            lv_obj_add_event_cb(rb, on_focus, LV_EVENT_FOCUSED, (void *)(intptr_t)last_i);
        }
        for (int k = 0; k < home_shown; k++) {
            int i = home_order[k];
            const app_entry_t *a = &apps_list[i];
            int is_fav = fav_find(a->path) >= 0;
            const void *img = home_icon_for(i);
            lv_obj_t *tile = lv_button_create(l);
            lv_obj_remove_style_all(tile);
            lv_obj_set_size(tile, 254, 152);
            lv_obj_set_style_radius(tile, 18, 0);
            lv_obj_set_style_bg_color(tile, card_bg, 0); lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
            lv_obj_set_style_pad_all(tile, 14, 0); lv_obj_set_style_pad_row(tile, 8, 0);
            lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_text_color(tile, M.cfg.light ? lv_color_hex(0x202124) : lv_color_hex(0xf2f2f2), 0);
            for (unsigned j = 0; j < 3; j++) {
                lv_obj_set_style_bg_color(tile, ac, sel[j]);
                lv_obj_set_style_text_color(tile, lv_color_white(), sel[j]);
            }
            if (img) {
                lv_obj_t *im = lv_image_create(tile); lv_image_set_src(im, img);
            } else {
                lv_obj_t *ic = lv_label_create(tile); lv_label_set_text(ic, LV_SYMBOL_FILE); lv_obj_set_style_text_font(ic, &inter_32, 0);
            }
            lv_obj_t *nm = lv_label_create(tile);
            lv_label_set_text(nm, a->name); lv_obj_set_width(nm, LV_PCT(100));
            lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_align(nm, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_style_text_font(nm, &inter_20, 0);
            char meta[24]; meta[0] = 0;
            if (M.cfg.sort_size) fmt_size(meta, sizeof meta, home_sz[i]);
            else if (a->version[0]) snprintf(meta, sizeof meta, "%s", a->version);
            if (meta[0]) {
                lv_obj_t *vr = lv_label_create(tile);
                lv_label_set_text(vr, meta); lv_obj_set_style_text_font(vr, &inter_16, 0); lv_obj_set_style_text_opa(vr, LV_OPA_60, 0);
            }
            if (is_fav) {
                lv_obj_t *fb = fav_badge(tile);
                lv_obj_add_flag(fb, LV_OBJ_FLAG_FLOATING);
                lv_obj_align(fb, LV_ALIGN_TOP_RIGHT, 0, 0);
            }
            lv_obj_add_event_cb(tile, on_app, LV_EVENT_CLICKED, (void *)(intptr_t)i);
            lv_obj_add_event_cb(tile, on_focus, LV_EVENT_FOCUSED, (void *)(intptr_t)i);
        }
    } else {
        if (last_i >= 0) {
            char rt[72]; snprintf(rt, sizeof rt, "%s : %s", TR("Resume", "Reprendre"), apps_list[last_i].name);
            lv_obj_t *rb = row(l, WUP_SYMBOL_CLOCK, rt, TR("LAST", "RÉCENT"), on_app, (void *)(intptr_t)last_i);
            lv_obj_add_event_cb(rb, on_focus, LV_EVENT_FOCUSED, (void *)(intptr_t)last_i);
        }
        for (int k = 0; k < home_shown; k++) {
            int i = home_order[k];
            char meta[24];
            const app_entry_t *a = &apps_list[i];
            int is_fav = fav_find(a->path) >= 0;
            const void *img = home_icon_for(i);
            if (M.cfg.sort_size) fmt_size(meta, sizeof meta, home_sz[i]);
            else snprintf(meta, sizeof meta, "%s", a->version);
            lv_obj_t *b = app_row(l, img ? img : LV_SYMBOL_FILE, a->name, a->description, meta[0] ? meta : NULL, on_app, (void *)(intptr_t)i);
            if (is_fav) {
                lv_obj_t *fb = fav_badge(b);
                if (meta[0]) lv_obj_move_to_index(fb, lv_obj_get_child_count(b) - 2);
            }
            lv_obj_add_event_cb(b, on_focus, LV_EVENT_FOCUSED, (void *)(intptr_t)i);
        }
    }
}
static void home_folder_screen(lv_obj_t *scr) {
    home_build_order_ex(home_folder);
    const folder_info_t *fi = folder_info(home_folder);
    char ttl[64];
    snprintf(ttl, sizeof ttl, "%s (%d)", fi->name, home_shown);
    lv_obj_t *l = page(scr, ttl,
        home_shown ? TR("L Fav    R Sort    Y Folder    ZR View    B Back",
                        "L Fav    R Tri    Y Dossier    ZR Vue    B Retour")
                   : TR("B Back", "B Retour"));
    if (!home_shown) {
        centred(l);
        lv_obj_set_style_pad_row(l, 14, 0);
        lv_obj_t *ib = lv_obj_create(l);
        lv_obj_remove_style_all(ib); lv_obj_set_size(ib, 76, 76); lv_obj_set_style_radius(ib, 20, 0);
        lv_obj_set_style_bg_color(ib, lv_color_hex(fi->color), 0); lv_obj_set_style_bg_opa(ib, LV_OPA_20, 0);
        lv_obj_t *ic = lv_label_create(ib); lv_label_set_text(ic, fi->symbol);
        lv_obj_set_style_text_font(ic, &inter_32, 0); lv_obj_set_style_text_color(ic, lv_color_hex(fi->color), 0); lv_obj_center(ic);
        lv_obj_t *t = lv_label_create(l);
        lv_label_set_text(t, TR("Empty Folder", "Dossier vide"));
        lv_obj_set_style_text_font(t, &inter_24, 0);
        lv_obj_t *s = lv_label_create(l);
        lv_label_set_text(s, TR("Install apps from + Store or move any app here with Y / Web UI.",
                                "Installez des apps depuis + Store ou déplacez une app ici."));
        lv_obj_set_style_text_font(s, &inter_16, 0); lv_obj_set_style_text_opa(s, LV_OPA_60, 0);
        return;
    }
    if (home_sel < 0 || home_sel >= apps_count || folders_get_app(apps_list[home_sel].path, apps_list[home_sel].name) != home_folder)
        home_sel = home_order[0];
    home_render_apps(l, home_folder);
}
static void home_screen(lv_obj_t *scr) {
    st_icons_free();                               /* (returning from the App Store: give its icons' heap back to home) */
    const char *ttl = M.cfg.fav_only ? TR("Homebrew Menu \xE2\x80\xA2 Favorites", "Homebrew Menu \xE2\x80\xA2 Favoris")
                    : M.cfg.folders  ? TR("Homebrew Menu \xE2\x80\xA2 Folders", "Homebrew Menu \xE2\x80\xA2 Dossiers")
                    : "Homebrew Menu";
    const char *hints = M.cfg.folders
        ? TR("+ Store    - Stream    ZR View    H Menu    X Settings",
             "+ Store    - Stream    ZR Vue    H Menu    X Réglages")
        : apps_count
            ? TR("+ Store    - Stream    L Fav    R Sort    ZR View    H Menu    X Settings",
                 "+ Store    - Stream    L Fav    R Tri    ZR Vue    H Menu    X Réglages")
            : TR("+ App Store    - Stream    ZR View    H Menu    X Settings",
                 "+ App Store    - Stream    ZR Vue    H Menu    X Réglages");
    lv_obj_t *l = page(scr, ttl, hints);

    if (M.cfg.folders) {
        int cnt[FOLDERS_COUNT] = { 0 };
        for (int i = 0; i < apps_count; i++) {
            if (M.cfg.fav_only && fav_find(apps_list[i].path) < 0) continue;
            cnt[folders_get_app(apps_list[i].path, apps_list[i].name)]++;
        }
        lv_obj_set_flex_flow(l, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_flex_align(l, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_hor(l, 24, 0); lv_obj_set_style_pad_ver(l, 14, 0);
        lv_obj_set_style_pad_column(l, 16, 0); lv_obj_set_style_pad_row(l, 12, 0);
        for (int f = 0; f < FOLDERS_COUNT; f++)
            make_folder_card(l, f, cnt[f], 0, on_home_folder, (void *)(intptr_t)f);
        return;
    }

    home_build_order();
    if (apps_count && home_shown == 0) {
        centred(l);
        lv_obj_set_style_pad_row(l, 16, 0);
        lv_obj_t *t = lv_label_create(l);
        lv_label_set_text(t, TR("No Favorite Apps", "Aucun favori épinglé"));
        lv_obj_set_style_text_font(t, &inter_24, 0);
        lv_obj_t *s = lv_label_create(l);
        lv_label_set_text(s, TR("Disable Favorites Only in Quick Menu (H), or press L on an app to pin it.",
                                "Désactivez Favoris uniquement dans Menu (H), ou appuyez sur L sur une app."));
        lv_obj_set_style_text_font(s, &inter_16, 0); lv_obj_set_style_text_opa(s, LV_OPA_60, 0);
        lv_obj_t *btn = lv_button_create(l);
        lv_obj_set_style_radius(btn, 14, 0); lv_obj_set_style_pad_hor(btn, 22, 0); lv_obj_set_style_pad_ver(btn, 10, 0);
        lv_obj_set_style_bg_color(btn, accent_color(), 0);
        lv_obj_t *bl = lv_label_create(btn);
        lv_label_set_text(bl, TR("Show All Apps", "Afficher toutes les apps"));
        lv_obj_set_style_text_color(bl, lv_color_white(), 0);
        lv_obj_add_event_cb(btn, on_fav_only, LV_EVENT_CLICKED, NULL);
        return;
    }
    if (apps_count) {
        home_render_apps(l, -1);
    } else {                                        /* an empty place for an app, and three words */
        centred(l);
        lv_obj_set_style_pad_row(l, 24, 0);
        lv_obj_t *slot = lv_obj_create(l);
        lv_obj_remove_style_all(slot); lv_obj_set_size(slot, 96, 96); lv_obj_set_style_radius(slot, 22, 0);
        lv_obj_set_style_border_width(slot, 3, 0); lv_obj_set_style_border_color(slot, lv_palette_main(LV_PALETTE_GREY), 0); lv_obj_set_style_border_opa(slot, LV_OPA_50, 0);
        lv_obj_t *plus = lv_label_create(slot);
        lv_label_set_text(plus, LV_SYMBOL_PLUS); lv_obj_set_style_text_font(plus, &inter_32, 0); lv_obj_set_style_text_opa(plus, LV_OPA_50, 0); lv_obj_center(plus);
        lv_obj_t *t = lv_label_create(l);
        lv_label_set_text(t, M.fs_ok ? TR("No Apps Installed", "Aucune application installée") : TR("Storage Not Available", "Stockage indisponible")); lv_obj_set_style_text_font(t, &inter_24, 0);
    }
}

/* ---- Storage (Settings): how the storage is used, as a bar in colours (apps, their data, the system, free), and the
   apps from the largest, each with its size; an app's page shows its sizes and deletes it with its data (the only
   place apps are deleted: the App Store installs and updates) */
#define C_APPS 0x2196f3
#define C_DATA 0xff9f0a
#define C_SYS  0x8e8e93
static struct { uint32_t app, data; int i; } stor[APPS_MAX];
static int stor_n, stor_pick, stor_deleting, stor_err;
static uint32_t stor_total, stor_used, stor_apps, stor_data;   /* KB */
static char stor_name[32], stor_path[96];
static void fmt_size(char *t, int cap, uint32_t kb) {
    if (!kb) snprintf(t, (size_t)cap, "%s", TR("Zero KB", "0 Ko"));
    else if (kb >= 1024) snprintf(t, (size_t)cap, TR("%u.%u MB", "%u,%u Mo"), (unsigned)(kb / 1024), (unsigned)(kb % 1024 * 10 / 1024));
    else snprintf(t, (size_t)cap, TR("%u KB", "%u Ko"), (unsigned)kb);
}
static void stor_compute(void) {
    stor_n = 0; stor_apps = stor_data = 0;
    stor_total = M.fs_ok ? fs_size_kb() : 0; stor_used = M.fs_ok ? fs_used_kb() : 0;
    if (!M.fs_ok) return;
    for (int i = 0; i < apps_count; i++) {
        uint32_t a, d; apps_sizes(i, &a, &d);
        stor[stor_n].app = (a + 1023) / 1024; stor[stor_n].data = (d + 1023) / 1024; stor[stor_n].i = i;
        stor_apps += stor[stor_n].app; stor_data += stor[stor_n].data; stor_n++;
    }
    stor_data += (apps_tree_bytes("/save") + 1023) / 1024;   /* (saves: data too) */
    for (int a = 1; a < stor_n; a++)                       /* (the largest first) */
        for (int b = a; b > 0 && stor[b].app + stor[b].data > stor[b - 1].app + stor[b - 1].data; b--) {
            __typeof__(stor[0]) t = stor[b]; stor[b] = stor[b - 1]; stor[b - 1] = t;
        }
}
static lv_obj_t *dot_label(lv_obj_t *parent, uint32_t colour, const char *text) {   /* the legend: a dot, a word */
    lv_obj_t *g = lv_obj_create(parent);
    lv_obj_remove_style_all(g); lv_obj_set_size(g, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(g, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(g, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(g, 8, 0);
    lv_obj_t *d = lv_obj_create(g);
    lv_obj_remove_style_all(d); lv_obj_set_size(d, 10, 10); lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(d, lv_color_hex(colour), 0); lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_t *l = lv_label_create(g); lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, &inter_16, 0); lv_obj_set_style_text_opa(l, LV_OPA_70, 0);
    return g;
}
static void stor_app_screen(lv_obj_t *scr);
static void on_stor_app(lv_event_t *e) { stor_pick = (int)(intptr_t)lv_event_get_user_data(e); push(stor_app_screen); }
static void storage_screen(lv_obj_t *scr) {
    lv_obj_t *l = page(scr, TR("Storage", "Stockage"), stor_n ? TR("B Back    A Select", "B Retour    A Choisir") : TR("B Back", "B Retour"));
    if (!M.fs_ok) { busy(l, TR("Storage Not Available", "Stockage indisponible"), "", NULL, NULL); return; }
    char t[64], a[16], b[16];
    /* the summary: the GamePad, how much is used, the bar, what its colours are */
    lv_obj_t *card = lv_obj_create(l);
    lv_obj_remove_style_all(card); lv_obj_set_size(card, LV_PCT(100), LV_SIZE_CONTENT); lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_hor(card, 16, 0); lv_obj_set_style_pad_top(card, 14, 0); lv_obj_set_style_pad_bottom(card, 18, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(card, 12, 0);
    lv_obj_t *top = lv_obj_create(card);
    lv_obj_remove_style_all(top); lv_obj_set_size(top, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_t *name = lv_label_create(top); lv_label_set_text(name, "GamePad"); lv_obj_set_style_text_font(name, &inter_24, 0);
    fmt_size(a, sizeof a, stor_used); fmt_size(b, sizeof b, stor_total);
    snprintf(t, sizeof t, TR("%s of %s Used", "%s utilisés sur %s"), a, b);
    lv_obj_t *used = lv_label_create(top); lv_label_set_text(used, t); lv_obj_set_style_text_opa(used, LV_OPA_60, 0);
    lv_obj_t *bar = lv_obj_create(card);
    lv_obj_remove_style_all(bar); lv_obj_set_size(bar, LV_PCT(100), 20); lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(bar, 6, 0); lv_obj_set_style_clip_corner(bar, true, 0);
    lv_obj_set_style_bg_color(bar, lv_color_hex(M.cfg.light ? 0xe5e5ea : 0x3a3a3c), 0); lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW); lv_obj_set_style_pad_column(bar, 2, 0);
    uint32_t sys = stor_used > stor_apps + stor_data ? stor_used - stor_apps - stor_data : 0;
    const struct { uint32_t kb, colour; } seg[3] = { { stor_apps, C_APPS }, { stor_data, C_DATA }, { sys, C_SYS } };
    lv_obj_update_layout(l);
    int w = lv_obj_get_content_width(card), total = (int)(stor_total ? stor_total : 1);
    for (int k = 0; k < 3; k++) if (seg[k].kb) {
        int px = (int)((long long)seg[k].kb * w / total); if (px < 4) px = 4;   /* (something there is always seen) */
        lv_obj_t *s = lv_obj_create(bar);
        lv_obj_remove_style_all(s); lv_obj_set_size(s, px, LV_PCT(100));
        lv_obj_set_style_bg_color(s, lv_color_hex(seg[k].colour), 0); lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    }
    lv_obj_t *legend = lv_obj_create(card);
    lv_obj_remove_style_all(legend); lv_obj_set_size(legend, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(legend, LV_FLEX_FLOW_ROW); lv_obj_set_style_pad_column(legend, 22, 0);
    dot_label(legend, C_APPS, "Apps"); dot_label(legend, C_DATA, TR("Data", "Données")); dot_label(legend, C_SYS, TR("System", "Système"));
    /* the apps, from the largest */
    if (!stor_n) { note(l, TR("No apps installed.", "Aucune application installée.")); return; }
    for (int k = 0; k < stor_n; k++) {
        int i = stor[k].i;
        const void *img = home_icon_for(i);
        fmt_size(a, sizeof a, stor[k].app + stor[k].data);
        app_row(l, img ? img : LV_SYMBOL_FILE, apps_list[i].name, apps_list[i].description, a, on_stor_app, (void *)(intptr_t)k);
    }
}
static void stor_delete_work(void) {                 /* (bg) */
    stor_err = apps_delete(stor[stor_pick].i);
    catalog_forget_app(stor_path);
    folders_forget_app(stor_path);
}
static void stor_delete_done(void) {
    stor_deleting = 0;
    apps_scan(); if (home_sel >= apps_count) home_sel = 0;
    stor_compute();
    if (stor_err) { show(); wup_alert(TR("Couldn't Delete", "Suppression impossible"), TR("Something went wrong. Try again.", "Une erreur est survenue. Réessayez."), "OK", NULL, NULL, 0); return; }
    depth--; going = -1; show();                    /* (back to Storage, without it) */
    char t[72]; snprintf(t, sizeof t, TR("\"%s\" Deleted", "« %s » supprimée"), stor_name);
    wup_notice(t, 1);
}
static void stor_delete_go(void) { stor_deleting = 1; show(); bg(stor_delete_work, stor_delete_done); }
static void on_stor_delete(lv_event_t *e) {
    (void)e; char t[72]; snprintf(t, sizeof t, TR("Delete \"%s\"?", "Supprimer « %s » ?"), stor_name);
    wup_alert(t, TR("The app and its data will be deleted. This can't be undone.", "L'application et ses données seront supprimées. Action irréversible."), TR("Delete", "Supprimer"), TR("Cancel", "Annuler"), stor_delete_go, 1);
}
static void on_stor_folder(lv_event_t *e) { (void)e; open_folder_picker(stor[stor_pick].i); }
static void stor_app_screen(lv_obj_t *scr) {
    const app_entry_t *ap = &apps_list[stor[stor_pick].i];
    snprintf(stor_name, sizeof stor_name, "%s", ap->name); snprintf(stor_path, sizeof stor_path, "%s", ap->path);
    if (stor_deleting) { busy(page(scr, stor_name, ""), TR("Deleting\xE2\x80\xA6", "Suppression\xE2\x80\xA6"), "", NULL, NULL); return; }
    char t[16];
    lv_obj_t *l = page(scr, stor_name, TR("B Back    A Select", "B Retour    A Choisir"));
    row(l, LV_SYMBOL_DIRECTORY, TR("Folder", "Dossier"), folder_info(folders_get_app(ap->path, ap->name))->name, on_stor_folder, NULL);
    row(l, NULL, "Version", ap->version[0] ? ap->version : "\xE2\x80\x94", NULL, NULL);
    row(l, NULL, TR("Developer", "Développeur"), ap->author[0] ? ap->author : "\xE2\x80\x94", NULL, NULL);
    fmt_size(t, sizeof t, stor[stor_pick].app); row(l, NULL, TR("App Size", "Taille de l'app"), t, NULL, NULL);
    fmt_size(t, sizeof t, stor[stor_pick].data); row(l, NULL, TR("Documents & Data", "Données"), t, NULL, NULL);
    lv_obj_t *del = row(l, LV_SYMBOL_TRASH, TR("Delete App", "Supprimer l'application"), NULL, on_stor_delete, NULL);
    lv_obj_set_style_margin_top(del, 18, 0);       /* (apart from what it describes) */
    lv_color_t red = lv_palette_main(LV_PALETTE_RED);
    lv_obj_set_style_text_color(del, red, 0);       /* red; selected: white on red */
    static const lv_style_selector_t on[] = { LV_STATE_FOCUS_KEY, LV_STATE_FOCUSED, LV_STATE_PRESSED };
    for (unsigned k = 0; k < 3; k++) { lv_obj_set_style_bg_color(del, red, on[k]); lv_obj_set_style_text_color(del, lv_color_white(), on[k]); }
    note(l, TR("Deleting the app also deletes its data.", "La suppression efface aussi les données de l'application."));
}
static void on_storage(lv_event_t *e) { (void)e; stor_compute(); push(storage_screen); }

/* ---- Integrated Flash File Explorer (/apps, /save, /photos, /nfc, /remotes, /config...) */
#define FILES_MAX 64
static char fe_dir[160] = "/";
static struct { char name[48]; uint32_t size; uint8_t is_dir; } fe_list[FILES_MAX];
static int fe_count;
static char fe_sel_path[192], fe_sel_name[48];

static void fe_fmt_bytes(char *t, int cap, uint32_t sz) {
    if (sz < 1024) snprintf(t, (size_t)cap, TR("%u B", "%u o"), (unsigned)sz);
    else if (sz < 1024u * 1024u) snprintf(t, (size_t)cap, TR("%u KB", "%u Ko"), (unsigned)((sz + 511) / 1024));
    else snprintf(t, (size_t)cap, TR("%u.%u MB", "%u,%u Mo"), (unsigned)(sz / (1024u * 1024u)), (unsigned)((sz % (1024u * 1024u)) * 10 / (1024u * 1024u)));
}
static int fe_has_ext(const char *name, const char *ext) {
    size_t nl = strlen(name), el = strlen(ext);
    if (nl < el) return 0;
    return ci_cmp(name + nl - el, ext) == 0;
}
static void fe_join_path(char *out, int cap, const char *dir, const char *name) {
    if (!dir[1]) snprintf(out, (size_t)cap, "/%s", name);
    else snprintf(out, (size_t)cap, "%s/%s", dir, name);
}
static void fe_scan(void) {
    fe_count = 0;
    if (!M.fs_ok) return;
    lfs_dir_t d; struct lfs_info inf;
    if (lfs_dir_open(&fs_lfs, &d, fe_dir)) return;
    while (fe_count < FILES_MAX && lfs_dir_read(&fs_lfs, &d, &inf) > 0) {
        if (!strcmp(inf.name, ".") || !strcmp(inf.name, "..")) continue;
        snprintf(fe_list[fe_count].name, sizeof fe_list[0].name, "%s", inf.name);
        fe_list[fe_count].size = inf.size;
        fe_list[fe_count].is_dir = (inf.type == LFS_TYPE_DIR) ? 1 : 0;
        fe_count++;
    }
    lfs_dir_close(&fs_lfs, &d);
    /* Sort: folders first, then alphabetical case-insensitive */
    for (int a = 1; a < fe_count; a++) {
        for (int b = a; b > 0; b--) {
            int swap = 0;
            if (fe_list[b].is_dir != fe_list[b - 1].is_dir) swap = fe_list[b].is_dir > fe_list[b - 1].is_dir;
            else swap = ci_cmp(fe_list[b].name, fe_list[b - 1].name) < 0;
            if (!swap) break;
            __typeof__(fe_list[0]) tmp = fe_list[b]; fe_list[b] = fe_list[b - 1]; fe_list[b - 1] = tmp;
        }
    }
}
static int fe_rm_tree(const char *path, int lvl) {
    if (lvl >= 8) return -1;
    struct lfs_info st;
    if (lfs_stat(&fs_lfs, path, &st)) return -1;
    if (st.type == LFS_TYPE_DIR) {
        for (;;) {
            lfs_dir_t d; struct lfs_info inf; char child[192]; int found = 0;
            if (lfs_dir_open(&fs_lfs, &d, path)) return -1;
            while (lfs_dir_read(&fs_lfs, &d, &inf) > 0) {
                if (!strcmp(inf.name, ".") || !strcmp(inf.name, "..")) continue;
                fe_join_path(child, sizeof child, path, inf.name);
                found = 1; break;
            }
            lfs_dir_close(&fs_lfs, &d);
            if (!found) break;
            if (fe_rm_tree(child, lvl + 1)) return -1;
        }
    }
    return lfs_remove(&fs_lfs, path);
}
static void fe_delete_go(void) {
    if (!fe_sel_path[0]) return;
    int err = fe_rm_tree(fe_sel_path, 0);
    if (!err && !strncmp(fe_sel_path, "/apps", 5)) { apps_scan(); if (home_sel >= apps_count) home_sel = 0; }
    fe_scan();
    focus_at[depth] = 0;
    show();
    if (err) wup_alert(TR("Couldn't Delete", "Suppression impossible"), fe_sel_path, "OK", NULL, NULL, 0);
    else { char m[72]; snprintf(m, sizeof m, TR("Deleted: %s", "Supprimé : %s"), fe_sel_name); wup_notice(m, 1); }
}
static void fe_ask_delete(const char *path, const char *name, int is_dir) {
    snprintf(fe_sel_path, sizeof fe_sel_path, "%s", path);
    snprintf(fe_sel_name, sizeof fe_sel_name, "%s", name);
    static char t[76];
    snprintf(t, sizeof t, TR("Delete \"%s\"?", "Supprimer « %s » ?"), name);
    wup_alert(t, is_dir ? TR("This folder and all its contents will be permanently deleted.", "Ce dossier et tout son contenu seront supprimés définitivement.")
                        : TR("This file will be permanently deleted.", "Ce fichier sera supprimé définitivement."),
              TR("Delete", "Supprimer"), TR("Cancel", "Annuler"), fe_delete_go, 1);
}
static void fe_launch_wup(void) {
    job_wait();
    const char *err = menu_start(fe_sel_path);
    if (!err) for (int t = 0; t < 30; t += 10) wup_lvgl_run(10);
    if (err) { static char t[76]; snprintf(t, sizeof t, TR("Can't Open \"%s\"", "Impossible d'ouvrir « %s »"), fe_sel_name); wup_alert(t, err, "OK", NULL, NULL, 0); }
}
static void fe_view_bmp(void) {
    uint8_t hdr[54];
    if (fs_read(fe_sel_path, 0, hdr, 54) != 54 || hdr[0] != 'B' || hdr[1] != 'M') {
        wup_alert(fe_sel_name, TR("Invalid BMP file.", "Fichier BMP invalide."), "OK", NULL, NULL, 0);
        return;
    }
    uint32_t off = (uint32_t)hdr[10] | (uint32_t)hdr[11] << 8 | (uint32_t)hdr[12] << 16 | (uint32_t)hdr[13] << 24;
    int32_t bw = (int32_t)((uint32_t)hdr[18] | (uint32_t)hdr[19] << 8 | (uint32_t)hdr[20] << 16 | (uint32_t)hdr[21] << 24);
    int32_t bh_s = (int32_t)((uint32_t)hdr[22] | (uint32_t)hdr[23] << 8 | (uint32_t)hdr[24] << 16 | (uint32_t)hdr[25] << 24);
    uint16_t bpp = (uint16_t)(hdr[28] | (uint16_t)hdr[29] << 8);
    uint32_t comp = (uint32_t)hdr[30] | (uint32_t)hdr[31] << 8 | (uint32_t)hdr[32] << 16 | (uint32_t)hdr[33] << 24;
    int top_down = bh_s < 0;
    int bh = top_down ? -bh_s : bh_s;
    if (bpp != 24 || comp != 0 || bw <= 0 || bw > 640 || bh <= 0 || bh > 480) {
        wup_alert(fe_sel_name, TR("Only uncompressed 24-bit BMP images up to 640x480 are supported.", "Seules les images BMP 24 bits non compressées (max 640×480) sont prises en charge."), "OK", NULL, NULL, 0);
        return;
    }
    int scale = (bw <= 320 && bh <= 240) ? 2 : 1;
    int dw = bw * scale, dh = bh * scale;
    int ox = (GFX_W - dw) / 2, oy = (GFX_H - dh) / 2;
    uint32_t row_bytes = ((uint32_t)bw * 3u + 3u) & ~3u;
    lfs_file_t f;
    if (lfs_file_open(&fs_lfs, &f, fe_sel_path, LFS_O_RDONLY)) return;
    lfs_file_seek(&fs_lfs, &f, (lfs_soff_t)off, LFS_SEEK_SET);
    const px_t bg = RGB(14, 16, 20), fg = RGB(240, 244, 248), ac = RGB(0, 150, 200);
    gfx_target_screen();
    gfx_fill(0, 0, GFX_W, GFX_H, bg);
    px_t *fb = gfx_fb();
    uint8_t rowbuf[640 * 3];
    for (int y = 0; y < bh; y++) {
        if (lfs_file_read(&fs_lfs, &f, rowbuf, row_bytes) < (lfs_ssize_t)(bw * 3)) break;
        int sy = top_down ? y : (bh - 1 - y);
        int dy = oy + sy * scale;
        if (dy < 0 || dy + scale > GFX_H) continue;
        for (int x = 0; x < bw; x++) {
            uint8_t bl = rowbuf[x * 3 + 0], gr = rowbuf[x * 3 + 1], rd = rowbuf[x * 3 + 2];
            px_t p = (px_t)(((rd >> 3) << 11) | ((gr >> 2) << 5) | (bl >> 3));
            int dx = ox + x * scale;
            fb[dy * GFX_W + dx] = p;
            if (scale == 2) {
                fb[dy * GFX_W + dx + 1] = p;
                fb[(dy + 1) * GFX_W + dx] = p;
                fb[(dy + 1) * GFX_W + dx + 1] = p;
            }
        }
    }
    lfs_file_close(&fs_lfs, &f);
    gfx_text_c(&font_body, 53, 46, "BMP", ac);
    gfx_text_c(&font_body, 800, 340, "[B]", ac);
    gfx_text_c(&font_body, 800, 368, TR("Back", "Retour"), fg);
    gfx_present_all();
    unsigned prev = wup_buttons();
    int tx = 0, ty = 0, t_was = wup_touch(&tx, &ty);
    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev; prev = b;
        int td = wup_touch(&tx, &ty);
        if ((pr & (WUP_B | WUP_A | WUP_HOME)) || (td && !t_was)) break;
        t_was = td;
        menu_poll();
        wup_sleep(16);
    }
    sound_click(); ui_haptic();
    going = 0;
    show();
}
static int fe_up(void) {
    if (!fe_dir[1]) return 0;                              /* already at "/" */
    char *sl = strrchr(fe_dir, '/');
    if (sl && sl != fe_dir) *sl = 0;
    else { fe_dir[0] = '/'; fe_dir[1] = 0; }
    fe_scan();
    focus_at[depth] = 0;
    going = -1;
    show();
    return 1;
}
static void on_fe_up(lv_event_t *e) { (void)e; fe_up(); }
static void on_fe_entry(lv_event_t *e) {
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= fe_count) return;
    char full[192];
    fe_join_path(full, sizeof full, fe_dir, fe_list[idx].name);
    if (fe_list[idx].is_dir) {
        snprintf(fe_dir, sizeof fe_dir, "%s", full);
        fe_scan();
        focus_at[depth] = 0;
        going = 1;
        show();
        return;
    }
    snprintf(fe_sel_path, sizeof fe_sel_path, "%s", full);
    snprintf(fe_sel_name, sizeof fe_sel_name, "%s", fe_list[idx].name);
    if (fe_has_ext(fe_sel_name, ".wup")) {
        static char t[76];
        snprintf(t, sizeof t, TR("Launch \"%s\"?", "Lancer « %s » ?"), fe_sel_name);
        wup_alert(t, fe_sel_path, TR("Launch", "Lancer"), TR("Cancel", "Annuler"), fe_launch_wup, 0);
        return;
    }
    if (fe_has_ext(fe_sel_name, ".bmp")) {
        defer(fe_view_bmp);
        return;
    }
    /* Text or binary info preview + delete button */
    static char body[360];
    char szs[24]; fe_fmt_bytes(szs, sizeof szs, fe_list[idx].size);
    int is_txt = fe_has_ext(fe_sel_name, ".txt") || fe_has_ext(fe_sel_name, ".ir") || fe_has_ext(fe_sel_name, ".json")
              || fe_has_ext(fe_sel_name, ".cfg") || fe_has_ext(fe_sel_name, ".ini") || fe_has_ext(fe_sel_name, ".md");
    if (is_txt && fe_list[idx].size > 0 && fe_list[idx].size <= 4096) {
        char raw[220];
        int got = fs_read(fe_sel_path, 0, raw, (uint32_t)(sizeof raw - 1));
        if (got < 0) got = 0;
        raw[got] = 0;
        for (int k = 0; k < got; k++) if ((unsigned char)raw[k] < 0x20 && raw[k] != '\n' && raw[k] != '\t') raw[k] = ' ';
        snprintf(body, sizeof body, "%s (%s)\n\n%s%s", fe_sel_path, szs, raw, fe_list[idx].size > (uint32_t)got ? "\xE2\x80\xA6" : "");
    } else {
        uint8_t b[16]; int got = fs_read(fe_sel_path, 0, b, 16);
        char hx[56]; int p = 0; hx[0] = 0;
        for (int k = 0; k < got && p + 3 < (int)sizeof hx; k++) p += snprintf(hx + p, sizeof hx - (size_t)p, "%02X ", b[k]);
        snprintf(body, sizeof body, TR("Path: %s\nSize: %s (%u bytes)\nHeader: %s",
                                       "Chemin : %s\nTaille : %s (%u octets)\nEn-tête : %s"),
                 fe_sel_path, szs, (unsigned)fe_list[idx].size, got > 0 ? hx : "\xE2\x80\x94");
    }
    wup_alert(fe_sel_name, body, TR("Delete", "Supprimer"), TR("Close", "Fermer"), fe_delete_go, 1);
}
static void fe_delete_focused(void) {
    int idx = focused_index();
    int has_up = fe_dir[1] != 0;
    if (has_up) idx--;
    if (idx < 0 || idx >= fe_count) return;
    char full[192];
    fe_join_path(full, sizeof full, fe_dir, fe_list[idx].name);
    fe_ask_delete(full, fe_list[idx].name, fe_list[idx].is_dir);
}
static void files_screen(lv_obj_t *scr) {
    char ttl[96];
    snprintf(ttl, sizeof ttl, "%s : %s", TR("Files", "Fichiers"), fe_dir);
    lv_obj_t *l = page(scr, ttl, fe_count ? TR("X Delete    B Back    A Open", "X Suppr.    B Retour    A Ouvrir") : TR("B Back", "B Retour"));
    if (!M.fs_ok) { busy(l, TR("Storage Not Available", "Stockage indisponible"), "", NULL, NULL); return; }
    if (fe_dir[1]) row(l, LV_SYMBOL_LEFT, "..", TR("Parent Folder", "Dossier parent"), on_fe_up, NULL);
    for (int i = 0; i < fe_count; i++) {
        char val[32];
        if (fe_list[i].is_dir) {
            char sub[192]; fe_join_path(sub, sizeof sub, fe_dir, fe_list[i].name);
            uint32_t kb = (apps_tree_bytes(sub) + 1023) / 1024;
            if (kb) fmt_size(val, sizeof val, kb);
            else snprintf(val, sizeof val, "%s", TR("Folder", "Dossier"));
        } else {
            fe_fmt_bytes(val, sizeof val, fe_list[i].size);
        }
        const char *ico = fe_list[i].is_dir ? LV_SYMBOL_DIRECTORY
                        : fe_has_ext(fe_list[i].name, ".wup") ? LV_SYMBOL_RIGHT
                        : fe_has_ext(fe_list[i].name, ".bmp") ? LV_SYMBOL_EYE_OPEN
                        : LV_SYMBOL_FILE;
        row(l, ico, fe_list[i].name, val, on_fe_entry, (void *)(intptr_t)i);
    }
    if (!fe_count) note(l, TR("This folder is empty.", "Ce dossier est vide."));
    else {
        char f[24], u[24], m[96];
        unsigned sz = fs_size_kb(), us = fs_used_kb();
        fmt_size(f, sizeof f, sz > us ? sz - us : 0); fmt_size(u, sizeof u, sz);
        snprintf(m, sizeof m, TR("%d item(s)  \xE2\x80\xA2  %s free of %s  \xE2\x80\xA2  Press X to delete",
                                 "%d élément(s)  \xE2\x80\xA2  %s libres sur %s  \xE2\x80\xA2  X pour supprimer"),
                 fe_count, f, u);
        note(l, m);
    }
}
static void files_open(void) {
    if (!M.fs_ok) { wup_notice(TR("Storage Not Available", "Stockage indisponible"), 0); return; }
    fe_dir[0] = '/'; fe_dir[1] = 0;
    fe_scan();
    push(files_screen);
}

/* ---- the menu's loop */
static void status_text(void) {
    char t[24];
    if (!status) return;
    int p = M.power.percent, on = M.ip[0] != 0, charging = M.power.charging;
#ifdef MENU_PREVIEW                                /* (pictures from the emulator, which has no Wi-Fi) */
    on = 1; p = 66; charging = 0;
#ifdef MENU_PREVIEW_CHARGING
    charging = 1;
#endif
#endif
    if (pc_ico) {
        if (dbgsrv_active() || ftpd_connected()) lv_obj_remove_flag(pc_ico, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(pc_ico, LV_OBJ_FLAG_HIDDEN);
    }
    snprintf(t, sizeof t, "%s%s%s", on ? LV_SYMBOL_WIFI : "", on && charging ? "  " : "", charging ? LV_SYMBOL_CHARGE : "");
    if (strcmp(lv_label_get_text(status), t)) lv_label_set_text(status, t);
    lv_obj_set_width(battery, p < 0 ? 0 : 2 + p * 22 / 100);      /* (inside the body: 24 pixels at most) */
    {                                              /* low (10 % or less, not on power): the charge red, as an iPhone's. No
                                                      alert: the pad's own power light warns, as on Nintendo's firmware */
        int low = p >= 0 && p <= 10 && !M.power.ac && !charging;
        lv_color_t ink = M.cfg.light ? lv_color_hex(0x202124) : lv_color_hex(0xf2f2f2);
        lv_obj_set_style_bg_color(battery, low ? lv_color_hex(0xff3b30) : ink, 0);
    }
    {                                              /* charging: the bolt alone; not: the battery alone */
        lv_obj_t *whole = lv_obj_get_parent(lv_obj_get_parent(battery));
        if (charging) lv_obj_add_flag(whole, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(whole, LV_OBJ_FLAG_HIDDEN);
    }
    if (batt_lbl) {
        if (M.cfg.batt_pct && p >= 0) {
            char bp[12]; snprintf(bp, sizeof bp, "%d%%", p);
            if (strcmp(lv_label_get_text(batt_lbl), bp)) lv_label_set_text(batt_lbl, bp);
            lv_obj_remove_flag(batt_lbl, LV_OBJ_FLAG_HIDDEN);
        } else lv_obj_add_flag(batt_lbl, LV_OBJ_FLAG_HIDDEN);
    }
    char c[16]; clock_text(c, sizeof c, 0);
    if (clk && strcmp(lv_label_get_text(clk), c)) { lv_label_set_text(clk, c); if (c[0]) lv_obj_remove_flag(clk, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(clk, LV_OBJ_FLAG_HIDDEN); }
}
void ui_start(int selected, unsigned flags) {
    updates = flags & (WUP_HO_UPD_CHECKED | WUP_HO_UPD_MENU | WUP_HO_UPD_APPS);
    home_led();                                    /* (the kernel turned it off while the app ran) */
    fav_load();
    folders_load();
    home_build_order();
    home_sel = selected < apps_count ? selected : 0;
    focus_at[0] = 0;
    for (int k = 0; k < apps_count; k++) if (home_order[k] == home_sel) { focus_at[0] = k; break; }
    last_input_ms = lv_tick_get();
    screen_asleep = screen_dimmed = 0;
    apply_theme();
    stack[0] = home_screen; depth = 0;
    (void)flags;
    sound_init(); lv_group_set_focus_cb(lv_group_get_default(), on_group_focus);
    wup_alert_sound = sound_note;
    show();
    sys_power(&M.power); status_text();
}
int ui_selected(void) { return home_sel; }
void ui_step(void) {
    static unsigned held = ~0u; static int ticks; static char had_ip;
    if (haptic_until && !diag_rumble_on && (int32_t)(lv_tick_get() - haptic_until) >= 0) {
        hw_rumble(0); haptic_until = 0;
    }
    unsigned b = wup_buttons(), pressed = b & ~held; held = b;
    if (hint_pressed) { pressed |= hint_pressed; hint_pressed = 0; }
    int tx_s = 0, ty_s = 0, touched = wup_touch(&tx_s, &ty_s);
    int stick_moved = abs(wup_stick(0, 0)) > 250 || abs(wup_stick(0, 1)) > 250 ||
                      abs(wup_stick(1, 0)) > 250 || abs(wup_stick(1, 1)) > 250;
    if (screen_asleep) {
        if (dbgsrv_update()->phase != DBG_UPD_IDLE || ((pressed || touched) && lv_tick_elaps(sleep_guard_ms) > 350)) {
            screen_asleep = 0; screen_dimmed = 0;
            hw_screen_power(1);
            hw_backlight(M.cfg.brightness * 10);
            home_led();
            last_input_ms = lv_tick_get();
            held = wup_buttons();
            if (dbgsrv_update()->phase == DBG_UPD_IDLE) return;
        } else {
            home_led();
            return;
        }
    }
    if (b || touched || stick_moved || dbgsrv_active() || ftpd_busy() || httpd_busy() || dbgsrv_update()->phase != DBG_UPD_IDLE) {
        last_input_ms = lv_tick_get();
        if (screen_dimmed) { screen_dimmed = 0; hw_backlight(M.cfg.brightness * 10); }
    } else if (!ui_busy() && stack[depth] != diag_screen && stack[depth] != erasing_screen &&
               stack[depth] != netloader_screen && stack[depth] != pc_upd_screen &&
               stack[depth] != pc_wait_screen && stack[depth] != nfc_screen) {
        uint32_t idle = lv_tick_elaps(last_input_ms);
        saver_load_cfg();
        if (saver_min_cfg && (!saver_ac_cfg || wup_power_ac())) {
            uint32_t slim = saver_ms[saver_min_cfg & 3];
            const char *sp = (slim && idle >= slim) ? saver_find_path() : NULL;
            if (sp) {
                last_input_ms = lv_tick_get();
                job_wait();
                if (!menu_start_arg(sp, "saver")) return;
            }
        }
        if (M.cfg.sleep_min) {
            uint32_t lim = sleep_ms[M.cfg.sleep_min & 3];
            if (lim && idle >= lim) {
                screen_asleep = 1; screen_dimmed = 0; sleep_guard_ms = lv_tick_get();
                hw_screen_power(0);
                home_led();
                return;
            } else if (lim > 15000 && idle >= lim - 15000 && !screen_dimmed) {
                screen_dimmed = 1;
                hw_backlight(10);
            }
        }
    }
    { static int had_pc;
      int now_pc = dbgsrv_active() || ftpd_connected();
      if (now_pc != had_pc) { had_pc = now_pc; status_text(); home_led(); } }
    if (ticks % 25 == 0) home_led();
    if (stack[depth] == pc_wait_screen) pc_wait_step();
    if (stack[depth] == nfc_screen) nfc_step(pressed);
    pc_upd_step(&pressed);
    if (stack[depth] == pc_upd_screen) return;
    if (stack[depth] == diag_screen) {
        if (deferred) { void (*f)(void) = deferred; deferred = 0; f(); held = wup_buttons(); return; }
        if (wup_alert_shown()) {
            if (pressed & (WUP_A | WUP_B | WUP_LEFT | WUP_RIGHT)) sound_click();
            wup_alert_step(pressed);
            return;
        }
        if (pressed & WUP_HOME) { pop(); return; }
        diag_step(pressed);
        return;
    }
    if (job_state == 2) { held = wup_buttons(); job_finish(); return; }
    if (job_state == 1) {                          /* working: the bar, if it has one; no buttons (but for a quiet job) */
        if (job_pct >= 0) {
            if (upd_bar) lv_bar_set_value(upd_bar, job_pct, LV_ANIM_OFF);
            if (st_bar) lv_bar_set_value(st_bar, job_pct, LV_ANIM_OFF);
        }
        if (!job_quiet) return;
    }
    if (deferred) { void (*f)(void) = deferred; deferred = 0; f(); held = wup_buttons(); return; }
    if (wup_alert_shown()) {                       /* an alert: the buttons are its own */
        if (pressed & (WUP_A | WUP_B | WUP_LEFT | WUP_RIGHT)) sound_click();
        wup_alert_step(pressed);
        return;
    }
    if (!depth && (pressed & WUP_TV)) { remote_open(); return; }
    if (pressed & WUP_A) { sound_click(); ui_haptic(); }
    {                                              /* the keyboard: a click for each key the selection moves to (held: each repeat) */
        static uint32_t kb_sel; static int on_kb;
        int here = stack[depth] == kb_screen && kb_obj;
        uint32_t sel = here ? lv_buttonmatrix_get_selected_button(kb_obj) : LV_BUTTONMATRIX_BUTTON_NONE;
        if (here && on_kb && !kb_tapped && sel != kb_sel && sel != LV_BUTTONMATRIX_BUTTON_NONE) sound_click();   /* (not on arriving) */
        kb_sel = sel; on_kb = here; kb_tapped = 0;
    }
    if (stack[depth] == erasing_screen || (stack[depth] == st_app_screen && st_working)) pressed &= ~WUP_B;   /* (no way back while it erases) */
    if (stack[depth] == update_screen) {
        if (upd_state == UPD_INSTALLING || upd_state == UPD_CHECKING || upd_state == UPD_DONE) pressed &= ~WUP_B;
        if ((upd_state == UPD_LIST || upd_state == UPD_FAILED) && (pressed & WUP_Y)) {
            pressed &= ~WUP_Y; sound_click(); upd_pick = -1; upd_state = UPD_CHECKING; show();
        }
    }
    if (stack[depth] == kb_screen && kb_obj) {
        kb_buttons(pressed, &pressed);              /* the keyboard: B, Y, X, -, +, L and R type */
        if (kb_typed) { kb_typed = 0; kb_unshift(); }
    }
    if (bright_row && (stack[depth] == settings_screen || stack[depth] == quick_screen) && lv_group_get_focused(lv_group_get_default()) == bright_row && (pressed & (WUP_LEFT | WUP_RIGHT)))
        bright_set(bright_level() + (pressed & WUP_RIGHT ? 1 : -1));   /* (Brightness selected: left and right set it) */
    if (pressed & WUP_B) {
        if (stack[depth] == files_screen && fe_up()) return;
        if (stack[depth] == netloader_screen) { wuplink_close(); nl_title = 0; }
        pop();
    } else if ((!depth || stack[depth] == home_folder_screen) && (pressed & (WUP_HOME | WUP_ZL))) push(quick_screen);
    else if (stack[depth] == quick_screen && (pressed & (WUP_HOME | WUP_ZL))) pop();
    else if (!depth && (pressed & WUP_X)) push(settings_screen);
    else if (!depth && (pressed & WUP_Y)) push(netloader_screen);
    else if (!depth && (pressed & WUP_MINUS)) stream_open();
    else if (!depth && (pressed & WUP_PLUS)) store_open();
    else if (!depth && (pressed & WUP_ZR)) {
        cycle_home_layout();
        sound_click(); ui_haptic();
        focus_at[0] = 0; shown = -1; show();
        char t[48]; snprintf(t, sizeof t, TR("View: %s", "Vue : %s"), home_layout_name());
        wup_notice(t, 1);
    } else if (!depth && !M.cfg.folders && apps_count && (pressed & WUP_L)) {
        if (home_sel >= 0 && home_sel < apps_count) {
            int on = fav_toggle(apps_list[home_sel].path);
            sound_click(); ui_haptic();
            home_build_order();
            int off = last_app_index() >= 0 ? 1 : 0;
            focus_at[0] = 0;
            for (int k = 0; k < home_shown; k++) if (home_order[k] == home_sel) { focus_at[0] = k + off; break; }
            shown = -1; show();
            wup_notice(on ? TR("Pinned to Favorites", "Épinglé aux favoris") : TR("Removed from Favorites", "Retiré des favoris"), 1);
        }
    } else if (!depth && !M.cfg.folders && apps_count && (pressed & WUP_R)) {
        M.cfg.sort_size = !M.cfg.sort_size; menu_save();
        sound_click(); ui_haptic();
        home_build_order();
        int off = last_app_index() >= 0 ? 1 : 0;
        focus_at[0] = 0;
        for (int k = 0; k < home_shown; k++) if (home_order[k] == home_sel) { focus_at[0] = k + off; break; }
        shown = -1; show();
        wup_notice(M.cfg.sort_size ? TR("Sorted by Size", "Trié par taille") : TR("Sorted by Name", "Trié par nom"), 1);
    } else if (stack[depth] == home_folder_screen && home_shown && (pressed & WUP_ZR)) {
        M.cfg.grid = !M.cfg.grid; menu_save();
        sound_click(); ui_haptic();
        focus_at[depth] = 0; shown = -1; show();
        wup_notice(M.cfg.grid ? TR("View: Grid", "Vue : Grille") : TR("View: List", "Vue : Liste"), 1);
    } else if (stack[depth] == home_folder_screen && home_shown && (pressed & WUP_Y)) {
        if (home_sel >= 0 && home_sel < apps_count) open_folder_picker(home_sel);
    } else if (stack[depth] == home_folder_screen && home_shown && (pressed & WUP_L)) {
        if (home_sel >= 0 && home_sel < apps_count) {
            int on = fav_toggle(apps_list[home_sel].path);
            sound_click(); ui_haptic();
            home_build_order_ex(home_folder);
            focus_at[depth] = 0;
            for (int k = 0; k < home_shown; k++) if (home_order[k] == home_sel) { focus_at[depth] = k; break; }
            shown = -1; show();
            wup_notice(on ? TR("Pinned to Favorites", "Épinglé aux favoris") : TR("Removed from Favorites", "Retiré des favoris"), 1);
        }
    } else if (stack[depth] == home_folder_screen && home_shown && (pressed & WUP_R)) {
        M.cfg.sort_size = !M.cfg.sort_size; menu_save();
        sound_click(); ui_haptic();
        home_build_order_ex(home_folder);
        focus_at[depth] = 0;
        for (int k = 0; k < home_shown; k++) if (home_order[k] == home_sel) { focus_at[depth] = k; break; }
        shown = -1; show();
        wup_notice(M.cfg.sort_size ? TR("Sorted by Size", "Trié par taille") : TR("Sorted by Name", "Trié par nom"), 1);
    }
    else if (stack[depth] == store_screen && st_loaded && (pressed & WUP_L)) { st_folder = -1; push(store_folder_screen); }
    else if ((stack[depth] == store_screen || stack[depth] == store_folder_screen) && st_loaded && (pressed & WUP_Y)) push(repos_screen);
    else if (stack[depth] == repos_screen && (pressed & WUP_X)) repo_remove(focused_index());   /* (the rows: the repositories first) */
    else if (stack[depth] == files_screen && (pressed & WUP_X)) fe_delete_focused();
    else if (stack[depth] == wifi_profiles_screen && (pressed & WUP_X)) prof_ask_delete(focused_index());
    if (stack[depth] == netloader_screen) netloader_step();
    if (++ticks % 100 == 0) {
        sys_power(&M.power); status_text();
    }
    /* apps copied or removed over file sharing appear by themselves: once the transfers are done and a second has
       passed (a program often sends several files) */
    static int changed;
    if (ftpd_apps_changed() || httpd_apps_changed()) changed = ticks;
    if (changed && !ftpd_busy() && !httpd_busy() && ticks - changed > 100) {
        changed = 0;
        int had = apps_count;
        apps_scan();
        if (!depth || stack[depth] == home_folder_screen) { if (home_sel >= apps_count) home_sel = 0; show(); }
        if (apps_count != had) wup_notice(apps_count > had ? TR("App Added", "Application ajoutée") : TR("App Removed", "Application supprimée"), 1);
    }
    static int ip_at;
    if (!(updates & WUP_HO_UPD_CHECKED) && had_ip && !depth && !wup_alert_shown() && !dbgsrv_active() && ticks - ip_at > 300)
        defer(news_check);                         /* (once per power-on: on the home screen, ~3 s after an address) */
    if (!!M.ip[0] != had_ip) {                      /* connected or lost: what shows the state is built again */
        had_ip = !!M.ip[0];
        ip_at = ticks;
        status_text();
        if (stack[depth] == settings_screen || stack[depth] == network_screen || stack[depth] == file_sharing_screen || stack[depth] == quick_screen) show();
    }
}
