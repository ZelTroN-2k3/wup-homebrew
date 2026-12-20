/* Moonlight for the Wii U GamePad: Moonlight TV's launcher (mariotaku/moonlight-tv: the computers on the left, the
 * apps' covers on the right) at the GamePad's size, for touch and the buttons. The computer is Sunshine for the Wii U
 * GamePad (sunshine-gamepad): gs.c pairs with it, lists its apps and launches one; the game then streams to the
 * GamePad over wup-homebrew's Stream, which this app carries (tools/mkstream.py) and starts; it starts Moonlight
 * again when it ends.
 *
 * Everything on the network runs in one worker thread, a job at a time; the screen (LVGL) is only ever touched here,
 * on the main thread, which takes the worker's results as they come. The D-pad moves to the nearest thing in its
 * direction (spatial navigation); A presses it, B goes back, HOME returns to the Homebrew Menu. */
#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wup.h"
#include "wup_lvgl.h"
#include "gs.h"
#include "pad.h"
#include "sound.h"

WUP_APP("Moonlight");
extern const unsigned char stream_wup[];
extern const uint32_t stream_wup_size;
extern const lv_image_dsc_t img_logo, img_cover;

#define NAV_W 232
#define COVER_W GS_COVER_W
#define COVER_H GS_COVER_H
#define TILE_R 10                               /* a cover's rounded corners */
#define MAXCOVERS 12                            /* (each 48 KB: the first ones) */
#define C_NAV 0x26292e
#define C_HEAD 0x1f2125
#define C_DETAIL 0x1b1d20
#define C_SUB 0xa6adb4
#define C_GREEN 0x4caf50
#define C_YELLOW 0xffb300
#define C_GREY 0x70777e
#define C_RED 0xe5484d
#define BLUE lv_palette_main(LV_PALETTE_BLUE)

/* ---- state */
#define MAXH 8
#define MAXA 48
enum { H_UNKNOWN, H_CHECKING, H_ONLINE, H_OFFLINE };
static gs_host hosts[MAXH];
static gs_session sessions[MAXH];             /* (their TLS sessions: sessions.bin) */
static int nhosts, sel, hstate[MAXH];
static gs_app apps[MAXA];
static int napps = -1, apps_of = -1;           /* the apps shown, and whose (-1: none yet) */
static struct { int app; uint8_t *px; lv_image_dsc_t dsc; } covers[MAXCOVERS];   /* the covers fetched (app -1: none) */
static void cache_name(char *f, size_t n, int host, int app) {   /* games_<uuid>.bin, cover_<uuid>_<app>.bin */
    char u[13]; snprintf(u, sizeof u, "%.12s", hosts[host].uuid);
    for (char *c = u; *c; c++) if (*c == '-') *c = '_';
    if (app) snprintf(f, n, "cover_%s_%d.bin", u, app); else snprintf(f, n, "games_%s.bin", u);
}
static void covers_clear(void);
static void cover_add(int app, const uint8_t *px);
static void cache_load(int host) {            /* what was shown last time, at once (the computer is asked meanwhile) */
    if (host < 0 || host >= nhosts || !hosts[host].uuid[0] || !hosts[host].cert_len) return;
    char f[64]; cache_name(f, sizeof f, host, 0);
    FILE *g = fopen(f, "rb"); if (!g) return;
    int n = 0;
    if (fread(&n, 4, 1, g) == 1 && n >= 0 && n <= MAXA && fread(apps, sizeof apps[0], (size_t)n, g) == (size_t)n) { napps = n; apps_of = host; }
    fclose(g);
    if (apps_of != host) return;
    covers_clear();
    static uint8_t px[COVER_W * COVER_H * 2];
    for (int k = 0; k < napps && k < MAXCOVERS; k++) {
        cache_name(f, sizeof f, host, apps[k].id);
        FILE *c = fopen(f, "rb"); if (!c) continue;
        if (fread(px, 1, sizeof px, c) == sizeof px) cover_add(apps[k].id, px);
        fclose(c);
    }
}
static void cache_save_games(int host) {
    char f[64]; cache_name(f, sizeof f, host, 0);
    FILE *g = fopen(f, "wb"); if (!g) return;
    fwrite(&napps, 4, 1, g); fwrite(apps, sizeof apps[0], (size_t)napps, g); fclose(g);
}
static void covers_clear(void) { for (int i = 0; i < MAXCOVERS; i++) { free(covers[i].px); covers[i].px = NULL; covers[i].app = 0; } }
static lv_obj_t *tiles[MAXA];
static void art_fade(void *o, int32_t v) { lv_obj_set_style_image_opa(o, (lv_opa_t)v, 0); }
static void cover_add(int app, const uint8_t *px) {   /* into a free slot, and into its tile if it shows */
    for (int k = 0; k < MAXCOVERS; k++) if (!covers[k].px) {
        /* RGB565 and then an alpha plane, its corners rounded in it (once, here): a tile clipping its corners
           (clip_corner) drew every cover off-screen on each frame, and anything moving over the grid stuttered */
        if (!(covers[k].px = malloc(COVER_W * COVER_H * 3))) return;
        memcpy(covers[k].px, px, COVER_W * COVER_H * 2); covers[k].app = app;
        uint8_t *al = covers[k].px + COVER_W * COVER_H * 2;
        memset(al, 255, COVER_W * COVER_H);
        for (int y = 0; y < TILE_R; y++) for (int x = 0; x < TILE_R; x++) {
            int in = 0;                                    /* (4 x 4 samples a pixel: a smooth edge) */
            for (int sy = 0; sy < 4; sy++) for (int sx = 0; sx < 4; sx++) {
                int dx = TILE_R * 8 - (x * 8 + sx * 2 + 1), dy = TILE_R * 8 - (y * 8 + sy * 2 + 1);
                in += dx * dx + dy * dy <= TILE_R * TILE_R * 64;
            }
            uint8_t a = (uint8_t)(in * 255 / 16);
            al[y * COVER_W + x] = al[y * COVER_W + COVER_W - 1 - x] = a;
            al[(COVER_H - 1 - y) * COVER_W + x] = al[(COVER_H - 1 - y) * COVER_W + COVER_W - 1 - x] = a;
        }
        covers[k].dsc = (lv_image_dsc_t){ .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8, .w = COVER_W, .h = COVER_H, .stride = COVER_W * 2 },
                                          .data_size = COVER_W * COVER_H * 3, .data = covers[k].px };
        for (int t = 0; t < napps; t++) if (apps[t].id == app && tiles[t]) {
            lv_obj_t *art = lv_obj_get_child(tiles[t], 0);
            lv_image_set_src(art, &covers[k].dsc); lv_obj_remove_flag(art, LV_OBJ_FLAG_HIDDEN);
            lv_anim_t fa; lv_anim_init(&fa); lv_anim_set_var(&fa, art); lv_anim_set_exec_cb(&fa, art_fade);   /* (fading in) */
            lv_anim_set_values(&fa, 0, 255); lv_anim_set_duration(&fa, 220); lv_anim_set_path_cb(&fa, lv_anim_path_ease_out); lv_anim_start(&fa);
            lv_obj_add_flag(lv_obj_get_child(tiles[t], 1), LV_OBJ_FLAG_HIDDEN);   /* (its name: the cover has it) */
        }
        return;
    }
}
static const lv_image_dsc_t *cover_of(int app) {
    for (int i = 0; i < MAXCOVERS; i++) if (covers[i].px && covers[i].app == app) return &covers[i].dsc;
    return &img_cover;
}
static int ready, net_ok, searching, busy_launch;

#define SAVE_MAGIC 0x32534f48u                  /* "HOS2" */
static void save(void) {
    FILE *f = fopen("hosts.bin", "wb");
    if (!f) return;
    uint32_t m = SAVE_MAGIC; fwrite(&m, 4, 1, f); fwrite(&nhosts, 4, 1, f); fwrite(&sel, 4, 1, f);
    fwrite(hosts, sizeof hosts[0], (size_t)nhosts, f); fclose(f);
}
static void save_sessions(void) {
    FILE *f = fopen("sessions.bin", "wb"); if (!f) return;
    fwrite(sessions, sizeof sessions[0], MAXH, f); fclose(f);
}
static void load(void) {
    FILE *sf = fopen("sessions.bin", "rb");
    if (sf) { if (fread(sessions, sizeof sessions[0], MAXH, sf) != MAXH) memset(sessions, 0, sizeof sessions); fclose(sf); }
    FILE *f = fopen("hosts.bin", "rb");
    if (!f) return;
    uint32_t m = 0;
    if (fread(&m, 4, 1, f) == 1 && m == SAVE_MAGIC && fread(&nhosts, 4, 1, f) == 1 && fread(&sel, 4, 1, f) == 1 && nhosts >= 0 && nhosts <= MAXH
        && fread(hosts, sizeof hosts[0], (size_t)nhosts, f) == (size_t)nhosts) { if (sel < 0 || sel >= nhosts) sel = 0; }
    else nhosts = sel = 0;
    fclose(f);
}

/* ---- the worker: jobs in, one result out at a time (the main thread takes it, then the next job runs) */
enum { J_IDENTITY = 1, J_INFO, J_DISCOVER, J_PAIR, J_APPS, J_LAUNCH, J_QUIT, J_COVER };
typedef struct { int kind, host, app, resume; char pin[5]; } job_t;
static job_t q[24];
static int qn;
static pthread_mutex_t qm = PTHREAD_MUTEX_INITIALIZER;
static sem_t qsem, taken;
static struct {
    job_t j; int r; char err[160]; gs_host h;
    gs_app apps[MAXA]; int napps;
    gs_session sess;
    char found[MAXH][64]; int nfound;
    uint8_t cover[COVER_W * COVER_H * 2];
} res;
static volatile int res_ready;
static void post(int kind, int host, int app, int resume, const char *pin) {
    pthread_mutex_lock(&qm);
    for (int i = 0; i < qn; i++) if (q[i].kind == kind && q[i].host == host && q[i].app == app && kind != J_LAUNCH) { pthread_mutex_unlock(&qm); return; }   /* (already asked) */
    if (qn < (int)(sizeof q / sizeof q[0])) { job_t j = { kind, host, app, resume, "" }; if (pin) snprintf(j.pin, sizeof j.pin, "%s", pin); q[qn++] = j; }
    pthread_mutex_unlock(&qm);
    sem_post(&qsem);
}
static void *worker(void *arg) {   /* (a wup thread: its return value is not used) */
    (void)arg;
    for (;;) {
        sem_wait(&qsem);
        pthread_mutex_lock(&qm);
        if (!qn) { pthread_mutex_unlock(&qm); continue; }
        job_t j = q[0]; memmove(q, q + 1, sizeof q[0] * (size_t)--qn);
        gs_host h; if (j.host >= 0 && j.host < MAXH) h = hosts[j.host]; else memset(&h, 0, sizeof h);
        if (j.host >= 0 && j.host < MAXH) res.sess = sessions[j.host]; else memset(&res.sess, 0, sizeof res.sess);
        gs_use_session(j.host >= 0 ? &res.sess : NULL);
        pthread_mutex_unlock(&qm);
        res.j = j; res.err[0] = 0; res.napps = 0; res.nfound = 0;
        int r = 0;
        switch (j.kind) {
        case J_IDENTITY: r = gs_identity("identity.bin", NULL); break;
        case J_INFO: r = gs_serverinfo(&h); break;
        case J_DISCOVER: res.nfound = pad_discover(res.found, MAXH, 2500); break;
        case J_PAIR: r = gs_serverinfo(&h); if (!r) r = gs_pair(&h, j.pin); break;
        case J_APPS: r = gs_applist(&h, res.apps, MAXA); res.napps = r; if (r > 0) r = 0; break;
        case J_LAUNCH: r = gs_launch(&h, j.app, j.resume, 0); break;
        case J_QUIT: r = gs_quit(&h); if (!r) gs_serverinfo(&h); break;
        case J_COVER: r = gs_appasset(&h, j.app, res.cover, sizeof res.cover); if (r > 0) r = 0; break;
        }
        res.r = r; res.h = h;
        if (r < 0) snprintf(res.err, sizeof res.err, "%s", gs_error());
        res_ready = 1;
        sem_wait(&taken);
    }
    return NULL;
}

/* ---- focus: the D-pad, by place (the nearest thing that can be pressed in that direction) */
static lv_obj_t *focus, *dlg;                  /* the focused thing; a dialog over everything (its own focus) */
static int focus_id = -1, focus_shown = 1;     /* (focus_id: kept across rebuilds; the buttons only: always shown) */
static int first_game = 1;                     /* (at the start: the first game selected once the games show, unless
                                                  something else was chosen first) */
#define FOCUSABLE LV_OBJ_FLAG_USER_1
static void caption_update(void);
static void show_focus(int on) {
    focus_shown = on;
    if (focus) { if (on) lv_obj_add_state(focus, LV_STATE_FOCUS_KEY); else lv_obj_remove_state(focus, LV_STATE_FOCUS_KEY); }
    caption_update();
}
/* the selected cover's name, in a blue rounded label just below it, fading in (D-pad only) */
static lv_obj_t *caption;
static void caption_fade(void *o, int32_t v) { lv_obj_set_style_opa(o, (lv_opa_t)v, 0); }
static void caption_update(void) {
    int id = focus ? (int)(intptr_t)lv_obj_get_user_data(focus) : -1;
    int show = focus_shown && id >= 0x300 && id < 0x300 + napps;
    if (caption && (!show || lv_obj_get_parent(caption) != lv_obj_get_parent(focus))) { lv_obj_delete(caption); caption = NULL; }
    if (!show) return;
    if (!caption) {
        caption = lv_label_create(lv_obj_get_parent(focus));
        lv_obj_add_flag(caption, LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_OVERFLOW_VISIBLE); lv_obj_remove_flag(caption, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(caption, BLUE, 0); lv_obj_set_style_bg_opa(caption, LV_OPA_COVER, 0);
        lv_obj_set_style_text_color(caption, lv_color_white(), 0); lv_obj_set_style_text_font(caption, &inter_16, 0);
        lv_obj_set_style_radius(caption, 14, 0); lv_obj_set_style_pad_hor(caption, 12, 0); lv_obj_set_style_pad_ver(caption, 5, 0);
        lv_label_set_long_mode(caption, LV_LABEL_LONG_DOT);
    }
    lv_label_set_text(caption, apps[id - 0x300].title);
    lv_obj_update_layout(focus);                 /* (just built, coming back from a game: its place not worked out yet) */
    lv_point_t tsz; lv_text_get_size(&tsz, apps[id - 0x300].title, &inter_16, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int w = tsz.x + 24 + 2; if (w > 280) w = 280;   /* (its own width, up to 280; then "…") */
    lv_obj_set_size(caption, w, lv_font_get_line_height(&inter_16) + 10);
    int x = lv_obj_get_x(focus) + COVER_W / 2 - w / 2;
    lv_obj_t *g = lv_obj_get_parent(focus);
    int maxx = lv_obj_get_content_width(g) - w; if (x > maxx) x = maxx; if (x < 0) x = 0;
    lv_obj_set_pos(caption, x, lv_obj_get_y(focus) + COVER_H + 20);
    lv_obj_move_foreground(caption);
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, caption); lv_anim_set_exec_cb(&a, caption_fade); lv_anim_set_values(&a, 0, 255);
    lv_anim_set_duration(&a, 140); lv_anim_start(&a);
}
static void set_focus(lv_obj_t *o) {
    if (focus) lv_obj_remove_state(focus, LV_STATE_FOCUS_KEY);
    focus = o; focus_id = o ? (int)(intptr_t)lv_obj_get_user_data(o) : -1;
    if (o) { lv_obj_scroll_to_view_recursive(o, LV_ANIM_ON); if (focus_shown) lv_obj_add_state(o, LV_STATE_FOCUS_KEY); }
    caption_update();
}
static void each(lv_obj_t *root, void (*f)(lv_obj_t *, void *), void *arg) {
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
        lv_obj_t *c = lv_obj_get_child(root, (int32_t)i);
        if (lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN)) continue;
        if (lv_obj_has_flag(c, FOCUSABLE)) f(c, arg);
        each(c, f, arg);
    }
}
typedef struct { lv_area_t from; int dx, dy; lv_obj_t *best; long score; int id; } seek_t;
static void seek_one(lv_obj_t *o, void *arg) {
    seek_t *s = arg;
    if (o == focus) return;
    lv_area_t a; lv_obj_get_coords(o, &a);
    long fx = (s->from.x1 + s->from.x2) / 2, fy = (s->from.y1 + s->from.y2) / 2, ox = (a.x1 + a.x2) / 2, oy = (a.y1 + a.y2) / 2;
    long along = s->dx ? (ox - fx) * s->dx : (oy - fy) * s->dy, across = s->dx ? labs(oy - fy) : labs(ox - fx);
    if (along <= 0) return;
    long score = along + across * 3;
    if (!s->best || score < s->score) { s->best = o; s->score = score; }
}
static void find_id(lv_obj_t *o, void *arg) { seek_t *s = arg; if (!s->best && (int)(intptr_t)lv_obj_get_user_data(o) == s->id) s->best = o; }
static void first_one(lv_obj_t *o, void *arg) { seek_t *s = arg; if (!s->best) s->best = o; }
static lv_obj_t *root(void) { return dlg ? dlg : lv_screen_active(); }
static void move(int dx, int dy) {
    first_game = 0;
    if (!focus || !focus_shown) {               /* (the first press shows where it is) */
        if (!focus) { seek_t s = { 0 }; each(root(), first_one, &s); set_focus(s.best); }
        show_focus(1); return;
    }
    seek_t s = { .dx = dx, .dy = dy }; lv_obj_get_coords(focus, &s.from);
    each(root(), seek_one, &s);
    if (s.best) { set_focus(s.best); sound_click(); }
}
static void refocus(void) {                    /* after a rebuild: the same thing, or the first */
    if (first_game && !dlg && apps_of == sel && napps > 0) { focus_id = 0x300; focus_shown = 1; first_game = 0; }
    seek_t s = { .id = focus_id }; focus = NULL;
    if (focus_id >= 0) each(root(), find_id, &s);
    if (!s.best) each(root(), first_one, &s);
    focus = s.best; if (focus && focus_shown) lv_obj_add_state(focus, LV_STATE_FOCUS_KEY);
    caption_update();
}
/* what selected looks like: blue (buttons, rows), a blue edge (covers: always there, clear until selected, so
   nothing inside moves). Text takes its colour from its button, so it turns
   white with the blue. */
#define C_BTN 0x3a3f46
static lv_style_transition_dsc_t tr_grow, tr_back;   /* (selected: a little larger, quickly; let go: back) */
static const lv_style_prop_t tr_props[] = { LV_STYLE_TRANSFORM_SCALE_X, LV_STYLE_TRANSFORM_SCALE_Y, LV_STYLE_OUTLINE_OPA, 0 };
static void on_press_click(lv_event_t *e) { (void)e; sound_click(); }
static lv_obj_t *focusable(lv_obj_t *o, int id) {
    static int tr_made;
    if (!tr_made) { lv_style_transition_dsc_init(&tr_grow, tr_props, lv_anim_path_ease_out, 120, 0, NULL);
                    lv_style_transition_dsc_init(&tr_back, tr_props, lv_anim_path_ease_out, 160, 0, NULL); tr_made = 1; }
    lv_obj_add_flag(o, FOCUSABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(o, (void *)(intptr_t)id);
    lv_group_remove_obj(o);
    lv_obj_set_style_shadow_width(o, 0, 0);
    lv_obj_add_event_cb(o, on_press_click, LV_EVENT_PRESSED, NULL);
    lv_obj_set_style_transition(o, &tr_back, 0);
    lv_obj_set_style_transition(o, &tr_grow, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_transition(o, &tr_grow, LV_STATE_PRESSED);
    if (id >= 0x300 && id < 0x380) {           /* a cover: a blue edge around it (outside the art), a little larger */
        lv_obj_set_style_outline_color(o, BLUE, 0); lv_obj_set_style_outline_width(o, 3, 0); lv_obj_set_style_outline_pad(o, 3, 0);
        lv_obj_set_style_outline_opa(o, LV_OPA_TRANSP, 0); lv_obj_set_style_outline_opa(o, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_transform_scale(o, 266, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_transform_scale(o, 246, LV_STATE_PRESSED);
    } else {                                    /* a button or a row: blue, pressed in a little */
        lv_obj_set_style_outline_width(o, 0, 0); lv_obj_set_style_outline_width(o, 0, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_bg_color(o, BLUE, LV_STATE_FOCUS_KEY); lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_text_color(o, lv_color_white(), LV_STATE_FOCUS_KEY);
        if (id >= 0x400) {
            lv_obj_set_style_transform_pivot_x(o, LV_PCT(50), 0); lv_obj_set_style_transform_pivot_y(o, LV_PCT(50), 0);
            lv_obj_set_style_transform_scale(o, 246, LV_STATE_PRESSED);
        }
    }
    return o;
}

/* ---- pieces */
#define INHERIT 0x1000000u                     /* (a label's colour: its parent's, which follows its state) */
static lv_obj_t *label(lv_obj_t *p, const char *t, const lv_font_t *f, uint32_t color) {
    lv_obj_t *l = lv_label_create(p); lv_label_set_text(l, t); lv_obj_set_style_text_font(l, f, 0);
    if (color != INHERIT) lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    return l;
}
enum { B_PLAIN, B_DESTROY };                    /* (destroy: red words, red when selected) */
static lv_obj_t *button(lv_obj_t *p, const char *t, int kind, int id, lv_event_cb_t cb, void *arg) {
    lv_obj_t *b = lv_button_create(p);
    lv_obj_set_height(b, 48); lv_obj_set_style_min_width(b, 132, 0); lv_obj_set_style_pad_hor(b, 28, 0); lv_obj_set_style_radius(b, 24, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_BTN), 0); lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(b, kind == B_DESTROY ? lv_color_hex(C_RED) : lv_color_white(), 0);
    lv_obj_t *l = label(b, t, &inter_20, INHERIT); lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, arg);
    focusable(b, id);
    lv_obj_set_style_bg_color(b, kind == B_DESTROY ? lv_color_hex(C_RED) : BLUE, LV_STATE_PRESSED);
    lv_obj_set_style_text_color(b, lv_color_white(), LV_STATE_PRESSED);
    if (kind == B_DESTROY) lv_obj_set_style_bg_color(b, lv_color_hex(C_RED), LV_STATE_FOCUS_KEY);
    return b;
}
static lv_obj_t *plain(lv_obj_t *p) {
    lv_obj_t *o = lv_obj_create(p); lv_obj_remove_style_all(o); lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return o;
}
static void rebuild(void);

/* ---- dialogs: a card over the dimmed screen; B closes it (unless it can't be left) */
static int dlg_kind;                           /* what it is (for B and for results) */
enum { D_NONE, D_PAIR, D_ADD, D_LAUNCH, D_QUIT, D_INFO };
static int before_dlg = -1;                    /* (what was selected before the dialog: selected again after it) */
static void dlg_in(void *o, int32_t v) {        /* fading in, rising a few pixels (and out, the same way back) */
    lv_obj_set_style_opa(o, (lv_opa_t)v, 0); lv_obj_set_style_translate_y(o, (255 - v) * 16 / 255, 0);
}
static void untouchable(lv_obj_t *o) {          /* (a dialog leaving: nothing in it can be tapped) */
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) untouchable(lv_obj_get_child(o, (int32_t)i));
}
static void dlg_gone(lv_anim_t *a) { lv_obj_delete_async(lv_obj_get_parent(a->var)); }
static void dlg_close(void) {                   /* it fades out and sinks; what was selected before is again */
    if (dlg) {
        lv_obj_t *dim = lv_obj_get_parent(dlg);
        lv_anim_delete(dlg, dlg_in);
        untouchable(dim);
        lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, dlg); lv_anim_set_exec_cb(&a, dlg_in);
        lv_anim_set_values(&a, lv_obj_get_style_opa(dlg, 0), 0); lv_anim_set_duration(&a, 130); lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
        lv_anim_set_completed_cb(&a, dlg_gone); lv_anim_start(&a);   /* (then the dim goes at once: fading it would draw the
                                                                         whole screen again every frame, too slow to be smooth) */
        dlg = NULL; dlg_kind = D_NONE; focus = NULL; focus_id = before_dlg;
    }
    refocus();
}
static lv_obj_t *dlg_open(int kind, int w) {
    if (dlg) dlg_close();
    if (focus) lv_obj_remove_state(focus, LV_STATE_FOCUS_KEY);
    before_dlg = focus_id; focus = NULL;
    lv_obj_t *dim = plain(lv_layer_top()); lv_obj_set_size(dim, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(dim, lv_color_black(), 0); lv_obj_set_style_bg_opa(dim, 150, 0); lv_obj_add_flag(dim, LV_OBJ_FLAG_CLICKABLE);
    dlg = plain(dim); lv_obj_set_width(dlg, w); lv_obj_set_height(dlg, LV_SIZE_CONTENT); lv_obj_center(dlg);
    lv_obj_set_style_bg_color(dlg, lv_color_hex(0x2b2e33), 0); lv_obj_set_style_bg_opa(dlg, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(dlg, 18, 0); lv_obj_set_style_pad_all(dlg, 28, 0);
    lv_obj_set_flex_flow(dlg, LV_FLEX_FLOW_COLUMN); lv_obj_set_flex_align(dlg, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(dlg, 14, 0);
    lv_obj_add_flag(dlg, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    dlg_kind = kind;
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, dlg); lv_anim_set_exec_cb(&a, dlg_in); lv_anim_set_values(&a, 0, 255);
    lv_anim_set_duration(&a, 180); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a);
    sound_click();
    return dlg;
}
static lv_obj_t *dlg_text(const char *title, const char *text) {
    lv_obj_t *t = label(dlg, title, &inter_24, 0xffffff); lv_obj_set_width(t, LV_PCT(100)); lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    if (text) { lv_obj_t *m = label(dlg, text, &inter_20, C_SUB); lv_obj_set_width(m, LV_PCT(100)); lv_label_set_long_mode(m, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_align(m, LV_TEXT_ALIGN_CENTER, 0); }
    return t;
}
static lv_obj_t *dlg_row(void) {
    lv_obj_t *r = plain(dlg); lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT); lv_obj_set_style_pad_top(r, 10, 0);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW); lv_obj_set_flex_align(r, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 16, 0);
    lv_obj_add_flag(r, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   /* (the focus ring is drawn outside the buttons) */
    return r;
}
static void on_dlg_close(lv_event_t *e) { (void)e; dlg_close(); }
static void info(const char *title, const char *text) {
    dlg_open(D_INFO, 520); dlg_text(title, text);
    button(dlg_row(), "OK", B_PLAIN, 0x500, on_dlg_close, NULL);
    focus = NULL; refocus();
}

/* pairing: a PIN to enter on the computer */
static char pin[5];
static void pair_start(lv_event_t *e) {
    (void)e;
    if (!ready || sel >= nhosts) return;
    uint32_t r; gs_random(&r, sizeof r); snprintf(pin, sizeof pin, "%04u", (unsigned)(r % 10000));
    dlg_open(D_PAIR, 560);
    char t[120]; snprintf(t, sizeof t, "Enter PIN on %s", hosts[sel].name[0] ? hosts[sel].name : hosts[sel].address);
    dlg_text(t, "In Sunshine on your computer, go to PIN and enter:");
    lv_obj_t *p = label(dlg, pin, &inter_32, 0xffffff); lv_obj_set_style_text_letter_space(p, 18, 0);
    lv_obj_set_style_pad_ver(p, 8, 0);
    button(dlg_row(), "Cancel", B_PLAIN, 0x500, on_dlg_close, NULL);
    focus = NULL; refocus();
    post(J_PAIR, sel, 0, 0, pin);
}

/* adding a computer by its address */
static lv_obj_t *add_ta;
static void add_key(lv_event_t *e) {
    const char *k = lv_event_get_user_data(e);
    if (!strcmp(k, LV_SYMBOL_BACKSPACE)) lv_textarea_delete_char(add_ta); else lv_textarea_add_text(add_ta, k);
}
static void add_done(lv_event_t *e) {
    (void)e;
    const char *ip = lv_textarea_get_text(add_ta);
    unsigned a, b, c, d; char x;
    if (sscanf(ip, "%u.%u.%u.%u%c", &a, &b, &c, &d, &x) != 4 || a > 255 || b > 255 || c > 255 || d > 255) return;
    int i;
    for (i = 0; i < nhosts && strcmp(hosts[i].address, ip); i++) ;
    if (i == nhosts && nhosts < MAXH) { memset(&hosts[nhosts], 0, sizeof hosts[0]); snprintf(hosts[nhosts].address, sizeof hosts[0].address, "%s", ip); nhosts++; }
    if (i < nhosts) { sel = i; hstate[i] = H_CHECKING; napps = -1; post(J_INFO, i, 0, 0, NULL); save(); }
    dlg_close(); rebuild();
}
static void add_open(lv_event_t *e) {
    (void)e;
    dlg_open(D_ADD, 420); lv_obj_set_style_pad_all(dlg, 20, 0); lv_obj_set_style_pad_row(dlg, 10, 0);
    dlg_text("Add Computer", "Enter the IP address shown in Sunshine.");
    add_ta = lv_textarea_create(dlg); lv_textarea_set_one_line(add_ta, true); lv_textarea_set_max_length(add_ta, 15);
    lv_obj_set_width(add_ta, LV_PCT(100)); lv_obj_set_style_text_font(add_ta, &inter_24, 0); lv_group_remove_obj(add_ta);
    lv_textarea_set_placeholder_text(add_ta, "192.168.1.20");
    static const char *keys[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", ".", "0", LV_SYMBOL_BACKSPACE };
    lv_obj_t *g = plain(dlg); lv_obj_set_size(g, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(g, LV_FLEX_FLOW_ROW_WRAP); lv_obj_set_flex_align(g, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(g, 8, 0); lv_obj_set_style_pad_column(g, 8, 0); lv_obj_add_flag(g, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    for (int i = 0; i < 12; i++) {
        lv_obj_t *k = lv_button_create(g); lv_obj_set_size(k, 112, 42); lv_obj_set_style_bg_color(k, lv_color_hex(C_BTN), 0);
        lv_obj_set_style_radius(k, 12, 0); lv_obj_set_style_text_color(k, lv_color_white(), 0);
        lv_obj_set_style_bg_color(k, BLUE, LV_STATE_PRESSED);
        lv_obj_center(label(k, keys[i], &inter_24, INHERIT));
        lv_obj_add_event_cb(k, add_key, LV_EVENT_CLICKED, (void *)keys[i]);
        focusable(k, 0x600 + i);
    }
    lv_obj_t *r = dlg_row(); lv_obj_set_style_pad_top(r, 4, 0);
    button(r, "Cancel", B_PLAIN, 0x510, on_dlg_close, NULL);
    button(r, "Add", B_PLAIN, 0x511, add_done, NULL);
    focus = NULL; focus_id = 0x601; refocus();
}

/* an app: start it (or go back to it); quit the one running */
static int pending_app;
static void launch(int app_id, int resume) {
    pending_app = app_id;
    FILE *lf = fopen("last.bin", "wb"); if (lf) { fwrite(&app_id, 4, 1, lf); fclose(lf); }   /* (selected again on coming back) */
    const char *title = "";
    for (int i = 0; i < napps; i++) if (apps[i].id == app_id) title = apps[i].title;
    dlg_open(D_LAUNCH, 460);
    char t[100]; snprintf(t, sizeof t, resume ? "Resuming %s\xE2\x80\xA6" : "Starting %s\xE2\x80\xA6", title);
    dlg_text(t, NULL);
    lv_obj_t *sp = lv_spinner_create(dlg); lv_obj_set_size(sp, 48, 48);
    busy_launch = 1;
    sound_click();
    post(J_LAUNCH, sel, app_id, resume, NULL);
}
static void on_quit(lv_event_t *e);
static void on_resume(lv_event_t *e) { (void)e; dlg_close(); launch(hosts[sel].current_game, 1); }
static void running_menu(int i) {              /* the game running there: go back to it, or quit it */
    dlg_open(D_QUIT, 420);
    dlg_text(apps[i].title, NULL);
    lv_obj_t *col = plain(dlg); lv_obj_set_size(col, LV_PCT(100), LV_SIZE_CONTENT); lv_obj_add_flag(col, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN); lv_obj_set_style_pad_row(col, 10, 0); lv_obj_set_style_pad_top(col, 6, 0);
    lv_obj_set_width(button(col, "Resume", B_PLAIN, 0x520, on_resume, NULL), LV_PCT(100));
    lv_obj_set_width(button(col, "Quit Game", B_DESTROY, 0x521, on_quit, NULL), LV_PCT(100));
    lv_obj_set_width(button(col, "Cancel", B_PLAIN, 0x522, on_dlg_close, NULL), LV_PCT(100));
    focus = NULL; focus_id = 0x520; refocus();
}
static void on_tile(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= napps || busy_launch || hstate[sel] != H_ONLINE) return;   /* (the saved list: not before the computer has answered) */
    if (apps[i].id == hosts[sel].current_game) running_menu(i);
    else launch(apps[i].id, 0);
}
static void quit_go(lv_event_t *e) {
    (void)e;
    dlg_close();
    dlg_open(D_LAUNCH, 420); dlg_text("Quitting\xE2\x80\xA6", NULL);
    lv_obj_t *sp = lv_spinner_create(dlg); lv_obj_set_size(sp, 48, 48);
    post(J_QUIT, sel, 0, 0, NULL);
}
static void on_quit(lv_event_t *e) {
    (void)e;
    if (dlg) dlg_close();
    const char *title = "This Game";
    for (int i = 0; i < napps; i++) if (apps[i].id == hosts[sel].current_game) title = apps[i].title;
    dlg_open(D_QUIT, 480);
    char t[100]; snprintf(t, sizeof t, "Quit %s?", title);
    dlg_text(t, "Any unsaved progress will be lost.");
    lv_obj_t *r = dlg_row();
    button(r, "Cancel", B_PLAIN, 0x500, on_dlg_close, NULL);
    button(r, "Quit", B_DESTROY, 0x501, quit_go, NULL);
    focus = NULL; refocus();
}
static void on_retry(lv_event_t *e) { (void)e; if (sel < nhosts) { hstate[sel] = H_CHECKING; post(J_INFO, sel, 0, 0, NULL); rebuild(); } }
static void on_host(lv_event_t *e) {
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i == sel && apps_of == sel) return;
    sel = i; napps = -1; apps_of = -1; covers_clear(); save();
    cache_load(i);
    if (hstate[i] != H_CHECKING) { hstate[i] = H_CHECKING; post(J_INFO, i, 0, 0, NULL); }
    rebuild();
}

/* ---- the screen: the computers on the left (Moonlight TV's navigation), the selected one's apps on the right */
static lv_obj_t *centred(lv_obj_t *detail) {
    lv_obj_t *c = plain(detail); lv_obj_set_size(c, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN); lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(c, 16, 0); lv_obj_set_style_pad_hor(c, 40, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    return c;
}
static void message(lv_obj_t *c, const char *title, const char *text) {
    lv_obj_t *t = label(c, title, &inter_24, 0xffffff); lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(t, LV_PCT(100)); lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    if (text) { lv_obj_t *m = label(c, text, &inter_20, C_SUB); lv_obj_set_width(m, LV_PCT(100)); lv_label_set_long_mode(m, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_align(m, LV_TEXT_ALIGN_CENTER, 0); }
}
static void draw_play(lv_event_t *e) {        /* a play triangle in the circle (the fonts have no play symbol) */
    lv_obj_t *o = lv_event_get_target(e);
    lv_area_t a; lv_obj_get_coords(o, &a);
    int cx = (a.x1 + a.x2) / 2 + 3, cy = (a.y1 + a.y2) / 2;
    lv_draw_triangle_dsc_t d; lv_draw_triangle_dsc_init(&d);
    d.bg_color = lv_color_hex(0x111111); d.bg_opa = LV_OPA_COVER;
    d.p[0].x = cx - 8; d.p[0].y = cy - 11; d.p[1].x = cx - 8; d.p[1].y = cy + 11; d.p[2].x = cx + 11; d.p[2].y = cy;
    lv_draw_triangle(lv_event_get_layer(e), &d);
}
static void detail_build(lv_obj_t *detail) {
    gs_host *h = sel < nhosts ? &hosts[sel] : NULL;
    const char *name = h ? (h->name[0] ? h->name : h->address) : "";
    char t[200];
    if (!net_ok) { message(centred(detail), "Not Connected to Wi-Fi", "Connect to Wi-Fi in the Homebrew Menu, then try again."); return; }
    if (!ready) {
        lv_obj_t *c = centred(detail); lv_obj_t *sp = lv_spinner_create(c); lv_obj_set_size(sp, 56, 56);
        message(c, "Setting Up\xE2\x80\xA6", "This only happens the first time."); return;
    }
    if (!h) {
        lv_obj_t *c = centred(detail);
        message(c, searching ? "Searching for Computers\xE2\x80\xA6" : "No Computers Found", "Make sure Sunshine is open on your computer and it's on the same Wi-Fi network as your GamePad.");
        if (searching) { lv_obj_t *sp = lv_spinner_create(c); lv_obj_set_size(sp, 40, 40); }
        button(c, "Add Computer", B_PLAIN, 0x400, add_open, NULL);
        return;
    }
    if ((hstate[sel] == H_CHECKING || hstate[sel] == H_UNKNOWN) && apps_of != sel) {
        lv_obj_t *c = centred(detail); lv_obj_t *sp = lv_spinner_create(c); lv_obj_set_size(sp, 56, 56);
        snprintf(t, sizeof t, "Connecting to %s\xE2\x80\xA6", name); message(c, t, NULL); return;
    }
    if (hstate[sel] == H_OFFLINE) {
        lv_obj_t *c = centred(detail);
        snprintf(t, sizeof t, "Can't Connect to %s", name);
        message(c, t, "Make sure your computer is on and Sunshine is open.");
        button(c, "Try Again", B_PLAIN, 0x401, on_retry, NULL);
        return;
    }
    if (!h->cert_len) {
        lv_obj_t *c = centred(detail);
        snprintf(t, sizeof t, "Pair with %s", name);
        message(c, t, "Pair your GamePad with this computer to play its games.");
        button(c, "Pair", B_PLAIN, 0x402, pair_start, NULL);
        return;
    }
    if (napps < 0 || apps_of != sel) {
        lv_obj_t *c = centred(detail); lv_obj_t *sp = lv_spinner_create(c); lv_obj_set_size(sp, 56, 56);
        snprintf(t, sizeof t, "Connecting to %s\xE2\x80\xA6", name); message(c, t, NULL); return;
    }
    if (!napps) { message(centred(detail), "No Games", "Install a game on Steam, or add one in Sunshine on your computer."); return; }
    /* the covers: box art, or Moonlight's default cover with the name; the one running has ▶ and offers Resume */
    lv_obj_t *grid = lv_obj_create(detail); lv_obj_remove_style_all(grid);
    lv_obj_set_size(grid, LV_PCT(100), LV_PCT(100)); lv_obj_set_style_pad_all(grid, 16, 0); lv_obj_set_style_pad_bottom(grid, 52, 0); lv_obj_set_style_pad_gap(grid, 14, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP); lv_obj_set_scroll_dir(grid, LV_DIR_VER); lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_OFF);
    for (int i = 0; i < napps; i++) {
        int running = apps[i].id == h->current_game;
        lv_obj_t *tile = lv_obj_create(grid); lv_obj_remove_style_all(tile);
        lv_obj_set_size(tile, COVER_W, COVER_H); lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(tile, TILE_R, 0);   /* (the art has its own rounded corners: cover_add) */
        /* until its art comes (or with none): a gradient of its own colour (from its name), the name in the middle */
        static const uint32_t hues[] = { 0x2f6fd6, 0x7a4fd1, 0xc2448f, 0xd0503c, 0xd9822b, 0x1f9a8a, 0x3c9a46, 0x4a55c7 };
        uint32_t hsh = 5381; for (const char *c = apps[i].title; *c; c++) hsh = hsh * 33 + (uint8_t)*c;
        lv_color_t hue = lv_color_hex(hues[hsh % (sizeof hues / sizeof hues[0])]);
        lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(tile, hue, 0);
        lv_obj_set_style_bg_grad_color(tile, lv_color_mix(lv_color_black(), hue, 140), 0); lv_obj_set_style_bg_grad_dir(tile, LV_GRAD_DIR_VER, 0);
        int has_art = cover_of(apps[i].id) != &img_cover;
        lv_obj_t *art = lv_image_create(tile); lv_obj_set_pos(art, 0, 0); lv_obj_remove_flag(art, LV_OBJ_FLAG_CLICKABLE);
        if (has_art) lv_image_set_src(art, cover_of(apps[i].id)); else lv_obj_add_flag(art, LV_OBJ_FLAG_HIDDEN);
        tiles[i] = tile;
        lv_obj_set_style_transform_pivot_x(tile, COVER_W / 2, 0); lv_obj_set_style_transform_pivot_y(tile, COVER_H / 2, 0);
        lv_obj_add_event_cb(tile, on_tile, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        focusable(tile, 0x300 + i);
        lv_obj_t *n = label(tile, apps[i].title, &inter_20, 0xffffff);   /* (child 1: hidden once the art is there) */
        lv_point_t sz; lv_text_get_size(&sz, apps[i].title, &inter_20, 0, 0, COVER_W - 20, LV_TEXT_FLAG_NONE);
        int lh = lv_font_get_line_height(&inter_20), lines = (sz.y + lh / 2) / lh;
        lv_obj_set_size(n, COVER_W - 20, (lines > 4 ? 4 : lines < 1 ? 1 : lines) * lh);   /* (four lines at most, then "…") */
        lv_label_set_long_mode(n, LV_LABEL_LONG_DOT); lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0); lv_obj_center(n);
        if (has_art) lv_obj_add_flag(n, LV_OBJ_FLAG_HIDDEN);
        if (running) {
            lv_obj_t *play = plain(tile); lv_obj_set_size(play, 52, 52);
            lv_obj_center(play);
            lv_obj_set_style_radius(play, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_bg_color(play, lv_color_white(), 0); lv_obj_set_style_bg_opa(play, LV_OPA_COVER, 0);
            lv_obj_add_event_cb(play, draw_play, LV_EVENT_DRAW_MAIN_END, NULL);
        }
    }
}
/* what the screen shows, worked out without building it: what kind of thing the pane shows (as detail_build picks),
   and a fingerprint of all the rest (the computers, the games). The same again: nothing is built (the start brings
   the saved games, then the computer's answer, then its list: three of the same screen, each one taking the
   selection away for a moment); only a computer's dot changed: it is coloured where it is */
static lv_obj_t *dots[MAXH];
static uint32_t dot_colour(int i) { return hstate[i] == H_OFFLINE ? C_GREY : hstate[i] != H_ONLINE ? 0x9aa0a6 : hosts[i].cert_len ? C_GREEN : C_YELLOW; }
static int view_kind(void) {
    if (!net_ok) return 1;
    if (!ready) return 2;
    if (sel >= nhosts) return searching ? 3 : 4;
    if ((hstate[sel] == H_CHECKING || hstate[sel] == H_UNKNOWN) && apps_of != sel) return 5;
    if (hstate[sel] == H_OFFLINE) return 6;
    if (!hosts[sel].cert_len) return 7;
    if (napps < 0 || apps_of != sel) return 5;
    return napps ? 9 : 8;
}
static uint32_t mix(uint32_t h, const void *p, size_t n) { const uint8_t *b = p; while (n--) h = (h ^ *b++) * 16777619u; return h; }
static uint32_t view_sig(int kind) {
    uint32_t h = mix(2166136261u, &kind, sizeof kind);
    h = mix(h, &sel, sizeof sel); h = mix(h, &nhosts, sizeof nhosts);
    for (int i = 0; i < nhosts; i++) { const char *n = hosts[i].name[0] ? hosts[i].name : hosts[i].address; h = mix(h, n, strlen(n) + 1); }
    if (kind == 9) {
        h = mix(h, &hosts[sel].current_game, sizeof hosts[sel].current_game);
        for (int i = 0; i < napps; i++) { h = mix(h, &apps[i].id, sizeof apps[i].id); h = mix(h, apps[i].title, strlen(apps[i].title) + 1); }
    }
    return h;
}
static int built_kind = -1; static uint32_t built_sig;
static void rebuild(void) {
    int kind = view_kind(); uint32_t sig = view_sig(kind);
    if (built_kind == kind && built_sig == sig) {     /* (the same: only the dots) */
        for (int i = 0; i < nhosts; i++) if (dots[i]) lv_obj_set_style_bg_color(dots[i], lv_color_hex(dot_colour(i)), 0);
        return;
    }
    caption = NULL;                             /* (it goes with the old screen) */
    memset(dots, 0, sizeof dots);
    { char l[96]; snprintf(l, sizeof l, "[moonlight] screen: host %d of %d, %d apps, running %d\n", sel, nhosts, napps, sel < nhosts ? hosts[sel].current_game : -1); wup_log(l); }
    memset(tiles, 0, sizeof tiles);
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(scr, lv_color_hex(C_DETAIL), 0);
    /* navigation: the logo and name, the computers, Add Computer */
    lv_obj_t *nav = plain(scr); lv_obj_set_size(nav, NAV_W, 480);
    lv_obj_set_style_bg_color(nav, lv_color_hex(C_NAV), 0); lv_obj_set_style_bg_opa(nav, LV_OPA_COVER, 0);
    lv_obj_t *head = plain(nav); lv_obj_set_size(head, NAV_W, 64);
    lv_obj_set_style_bg_color(head, lv_color_hex(C_HEAD), 0); lv_obj_set_style_bg_opa(head, LV_OPA_COVER, 0);
    lv_obj_t *logo = lv_image_create(head); lv_image_set_src(logo, &img_logo); lv_obj_align(logo, LV_ALIGN_LEFT_MID, 18, 0);
    lv_obj_align(label(head, "Moonlight", &inter_24, 0xffffff), LV_ALIGN_LEFT_MID, 66, 0);
    lv_obj_t *list = plain(nav); lv_obj_set_pos(list, 0, 72); lv_obj_set_size(list, NAV_W, 480 - 72 - 64);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN); lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_pad_hor(list, 8, 0); lv_obj_set_style_pad_row(list, 4, 0);   /* (rows: rounded, a little in from the edges) */
    for (int i = 0; i < nhosts; i++) {
        lv_obj_t *row = lv_obj_create(list); lv_obj_remove_style_all(row); lv_obj_set_size(row, NAV_W - 16, 52);
        lv_obj_set_style_radius(row, 10, 0);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(row, lv_color_hex(i == sel ? C_BTN : 0x33373d), 0);
        lv_obj_set_style_bg_opa(row, i == sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(0x40454d), LV_STATE_PRESSED); lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
        lv_obj_set_style_text_color(row, lv_color_white(), 0);
        lv_obj_add_event_cb(row, on_host, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        focusable(row, 0x100 + i);
        uint32_t dot = dot_colour(i);
        lv_obj_t *d = dots[i] = plain(row); lv_obj_set_size(d, 12, 12); lv_obj_align(d, LV_ALIGN_LEFT_MID, 14, 0);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_bg_color(d, lv_color_hex(dot), 0); lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_t *n = label(row, hosts[i].name[0] ? hosts[i].name : hosts[i].address, &inter_20, INHERIT);
        lv_obj_set_size(n, NAV_W - 68, lv_font_get_line_height(&inter_20)); lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);   /* (one line) */
        lv_obj_align(n, LV_ALIGN_LEFT_MID, 38, 0);
    }
    lv_obj_t *add = lv_obj_create(nav); lv_obj_remove_style_all(add); lv_obj_set_size(add, NAV_W - 16, 52); lv_obj_align(add, LV_ALIGN_BOTTOM_MID, 0, -8);
    lv_obj_set_style_radius(add, 10, 0);
    lv_obj_set_style_bg_color(add, lv_color_hex(0x40454d), LV_STATE_PRESSED); lv_obj_set_style_bg_opa(add, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_text_color(add, lv_color_hex(C_SUB), 0);
    lv_obj_add_event_cb(add, add_open, LV_EVENT_CLICKED, NULL);
    focusable(add, 0x200);
    lv_obj_align(label(add, LV_SYMBOL_PLUS "   Add Computer", &inter_20, INHERIT), LV_ALIGN_LEFT_MID, 14, 0);
    /* the selected computer */
    lv_obj_t *detail = plain(scr); lv_obj_set_pos(detail, NAV_W, 0); lv_obj_set_size(detail, 854 - NAV_W, 480);
    detail_build(detail);
    /* the pane fades in when what it shows changes: another computer (sliding, from below or above in the list's
       order: from the right or the left), or this one's state (in place); the same thing again (the list refreshed):
       at once */
    static int shown_sel = -1;
    int dir = shown_sel < 0 ? 0 : sel != shown_sel ? (sel > shown_sel ? 1 : -1) : kind != built_kind ? 2 : 0;
    shown_sel = sel; built_kind = kind; built_sig = sig;
    wup_lvgl_load(scr, dir ? detail : NULL, dir);
    if (!dlg) refocus();
}

/* ---- the worker's results */
static int want_exec;
static void take(void) {
    job_t j = res.j;
    { char l[96]; snprintf(l, sizeof l, "[moonlight] job %d host %d app %d -> %d\n", j.kind, j.host, j.app, res.r); wup_log(l); }
    int i = j.host;
    if (i >= 0 && i < nhosts) {                /* (what the computer said about itself) */
        gs_host *h = &hosts[i];
        if (res.h.name[0]) snprintf(h->name, sizeof h->name, "%s", res.h.name);
        if (res.h.uuid[0]) snprintf(h->uuid, sizeof h->uuid, "%s", res.h.uuid);
        h->current_game = res.h.current_game;
        if (j.kind == J_INFO || j.kind == J_PAIR) { h->cert_len = res.h.cert_len; memcpy(h->cert, res.h.cert, res.h.cert_len); }
        if (res.sess.ok && memcmp(&sessions[i], &res.sess, sizeof res.sess)) { sessions[i] = res.sess; save_sessions(); }
    }
    switch (j.kind) {
    case J_IDENTITY:
        if (res.r) { info("Can't Start Moonlight", res.err); break; }
        ready = 1;
        for (int k = 0; k < nhosts; k++) { hstate[k] = H_CHECKING; post(J_INFO, k, 0, 0, NULL); }
        searching = 1; post(J_DISCOVER, -1, 0, 0, NULL);
        break;
    case J_DISCOVER:
        searching = 0;
        for (int k = 0; k < res.nfound; k++) {
            int m; for (m = 0; m < nhosts && strcmp(hosts[m].address, res.found[k]); m++) ;
            if (m == nhosts && nhosts < MAXH) {
                memset(&hosts[nhosts], 0, sizeof hosts[0]); snprintf(hosts[nhosts].address, sizeof hosts[0].address, "%s", res.found[k]);
                hstate[nhosts] = H_CHECKING; post(J_INFO, nhosts, 0, 0, NULL); nhosts++;
            }
        }
        save();
        break;
    case J_INFO:
        if (i >= nhosts) break;
        hstate[i] = res.r ? H_OFFLINE : H_ONLINE;
        save();
        if (!res.r && i == sel && hosts[i].cert_len) post(J_APPS, i, 0, 0, NULL);
        break;
    case J_PAIR:
        if (dlg_kind == D_PAIR) dlg_close();
        if (res.r) { if (j.host == sel) info("Couldn't Pair", res.err); break; }
        hstate[i] = H_ONLINE; save();
        post(J_APPS, i, 0, 0, NULL);
        break;
    case J_APPS:
        if (i != sel) break;
        if (res.r == -401) { hosts[i].cert_len = 0; save(); break; }   /* (unpaired on the computer) */
        if (res.r < 0) { hstate[i] = H_OFFLINE; break; }
        if (apps_of != i) covers_clear();
        { int was = focus_id >= 0x300 && focus_id < 0x300 + napps ? apps[focus_id - 0x300].id : 0;
          memcpy(apps, res.apps, sizeof apps[0] * (size_t)res.napps); napps = res.napps; apps_of = i;
          for (int k = 0; was && k < napps; k++) if (apps[k].id == was) focus_id = 0x300 + k; }
        cache_save_games(i);
        for (int k = 0; k < napps && k < MAXCOVERS; k++) if (cover_of(apps[k].id) == &img_cover) post(J_COVER, i, apps[k].id, 0, NULL);
        break;
    case J_COVER:                              /* (one more cover: into its tile, without building the screen again; kept) */
        if (res.r || i != apps_of) return;
        cover_add(j.app, res.cover);
        { char f[64]; cache_name(f, sizeof f, i, j.app); FILE *c = fopen(f, "wb"); if (c) { fwrite(res.cover, 1, sizeof res.cover, c); fclose(c); } }
        return;
    case J_LAUNCH:
        busy_launch = 0;
        if (res.r) { dlg_close(); info("Couldn't Start Game", res.err); break; }
        want_exec = 1;
        break;
    case J_QUIT:
        if (dlg_kind == D_LAUNCH) dlg_close();
        if (res.r) info("Couldn't Quit Game", res.err);
        break;
    }
    if (!want_exec && dlg_kind != D_PAIR && dlg_kind != D_ADD && dlg_kind != D_LAUNCH && dlg_kind != D_QUIT && dlg_kind != D_INFO) rebuild();
    else if (!want_exec && !dlg) rebuild();
}

int main(void) {
    { char l[160]; snprintf(l, sizeof l, "[moonlight] start, arg \"%s\"\n", wup_arg()); wup_log(l); }
    wup_lvgl_init();
    lv_display_set_theme(lv_display_get_default(), lv_theme_default_init(lv_display_get_default(), BLUE, lv_palette_main(LV_PALETTE_RED), true, &inter_20));
    lv_indev_set_group(wup_lvgl_keys(), NULL);  /* (the buttons are ours: by place) */
    wup_lvgl_touch_enable(0);                   /* (the buttons only: no touch) */
    load();
    cache_load(sel);
    if (!strcmp(wup_arg(), "streamed")) {            /* back from a game: its cover selected, as on a console */
        int last = 0; FILE *lf = fopen("last.bin", "rb");
        if (lf) { if (fread(&last, 4, 1, lf) != 1) last = 0; fclose(lf); }
        for (int k = 0; k < napps; k++) if (apps[k].id == last) { focus_id = 0x300 + k; focus_shown = 1; first_game = 0; }
    }
#ifdef MOONLIGHT_PREVIEW                       /* (pictures from the emulator, which has no network): the state shown */
    net_ok = 1; ready = 1;
    int pv = MOONLIGHT_PREVIEW;
    nhosts = 2; sel = 0; snprintf(hosts[0].name, 64, "Fractal"); hosts[0].cert_len = 1; snprintf(hosts[1].name, 64, "Living Room PC");
    hstate[0] = H_ONLINE; hstate[1] = H_OFFLINE;
    static const char *t[] = { "Desktop", "Steam Big Picture", "Hollow Knight", "Celeste", "Portal 2", "Stardew Valley", "Hades",
        "The Legend of Heroes: Trails of Cold Steel IV", "Cyberpunk 2077", "Forza Horizon 5", "Elden Ring", "Dave the Diver", "Balatro" };
    int nt = pv == 9 ? 13 : 7;
    for (napps = 0; napps < nt; napps++) { apps[napps].id = napps + 1; snprintf(apps[napps].title, 64, "%s", t[napps]); }
    apps_of = 0; hosts[0].current_game = 2;
    if (pv == 2) { nhosts = 0; searching = 1; }
    if (pv == 3) { sel = 1; }
    if (pv == 4 || pv == 5) hosts[0].cert_len = 0;
    if (pv == 9) { nhosts = 5; snprintf(hosts[2].name, 64, "A Computer With a Very Long Name Indeed"); snprintf(hosts[3].name, 64, "Office"); snprintf(hosts[4].name, 64, "192.168.4.20");
                   hstate[2] = hstate[3] = H_ONLINE; hstate[4] = H_CHECKING; }
    if (pv == 10) { napps = -1; apps_of = -1; }
    for (int k = 0; k < MAXCOVERS && k < napps; k++) {   /* (covers put next to the app for the pictures: pv_cover_<id>.bin) */
        char f[32]; snprintf(f, sizeof f, "pv_cover_%d.bin", apps[k].id);
        FILE *cf = fopen(f, "rb"); if (!cf) continue;
        static uint8_t px[COVER_W * COVER_H * 2];
        if (fread(px, 1, sizeof px, cf) == sizeof px) cover_add(apps[k].id, px);
        fclose(cf);
    }
    if (pv == 11) napps = 0;
    rebuild();
    if (pv == 5) pair_start(NULL);
    if (pv == 6) add_open(NULL);
    if (pv == 7) running_menu(1);
    if (pv == 13) on_quit(NULL);
    if (pv == 8) info("Couldn't Start Game", "Another game is running. Quit it first.");
    if (pv == 12) launch(1, 0);
#else
    net_ok = wup_net_init() == 0;
    sem_init(&qsem, 0, 0); sem_init(&taken, 0, 0);
    /* the worker: below the screen's priority (threads of one priority don't take turns: a key being made would
       stop the screen), with room for TLS, RSA and the certificates */
    int th = wup_thread_start((void (*)(void *))worker, NULL, 128 * 1024, -1);
    if (th >= 0) wup_thread_detach(th);
#ifdef MOONLIGHT_KEYTEST                       /* (the emulator, which has no network: the key made all the same) */
    net_ok = 1;
#endif
    if (net_ok) post(J_IDENTITY, -1, 0, 0, NULL);
#endif
    rebuild();
    unsigned held = wup_buttons();
    for (;;) {
        wup_lvgl_run(8);
        if (res_ready) { res_ready = 0; take(); sem_post(&taken); }
        if (want_exec) break;
        unsigned b = wup_buttons(), pressed = b & ~held; held = b;
        if (pressed & WUP_HOME) break;
        if (pressed & WUP_UP) move(0, -1);
        if (pressed & WUP_DOWN) move(0, 1);
        if (pressed & WUP_LEFT) move(-1, 0);
        if (pressed & WUP_RIGHT) move(1, 0);
        if (pressed & WUP_A) {
            if (!focus_shown) show_focus(1);
            else if (focus) lv_obj_send_event(focus, LV_EVENT_CLICKED, NULL);
        }
        if (pressed & WUP_B) {
            if (dlg && dlg_kind != D_LAUNCH) dlg_close();
        }
    }
    wup_log(want_exec ? "[moonlight] to Stream\n" : "[moonlight] to the menu\n");
    if (want_exec && !wup_exec_mem(stream_wup, stream_wup_size, wup_app_path())) return 0;
    return 0;
}
