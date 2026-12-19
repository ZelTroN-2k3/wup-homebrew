/* wup_main.c: Entry point, embedded Shareware v1.4 (.CK4) auto-extractor,
 *             error UI, rumble timer, and clean exit bridge for Commander Keen 4. */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wup.h"
#include "wup_keen.h"

WUP_APP("Commander Keen 4");

typedef struct { const char *name; uint32_t off, comp, raw; } ck4_entry_t;
extern const uint8_t ck4_blob[];
extern const int ck4_count;
extern const ck4_entry_t ck4_entries[];

static char resolved_datadir[128] = "";
static char resolved_savedir[128] = "/save/commander_keen_4";
static int large_rest_taken = 0;
static int audio_muted = 0;
static jmp_buf quit_jmp;
static int quit_jmp_armed = 0;
static char quit_err_msg[256] = "";
static uint32_t t0_us = 0;
static uint32_t rumble_until_ms = 0;

static uint32_t keen_ms(void) {
    return (uint32_t)((wup_us() - t0_us) / 1000u);
}

int wup_keen_is_large_rest_taken(void) { return large_rest_taken; }
void wup_keen_mark_large_rest_taken(void) { large_rest_taken = 1; }
int wup_keen_audio_muted(void) { return audio_muted; }

void wup_keen_rumble(int ms) {
    if (ms <= 0) return;
    uint32_t end = keen_ms() + (uint32_t)ms;
    if ((int32_t)(end - rumble_until_ms) > 0) rumble_until_ms = end;
    wup_rumble(1);
}

void wup_keen_update_rumble(void) {
    if (rumble_until_ms && (int32_t)(keen_ms() - rumble_until_ms) >= 0) {
        rumble_until_ms = 0;
        wup_rumble(0);
    }
}

void wup_keen_show_error(const char *msg) {
    if (msg && *msg) {
        wup_log("[keen4] ERROR: ");
        wup_log(msg);
        wup_log("\n");
    }
    if (large_rest_taken) return;
    wup_screen();
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(22, 18, 46), C24(10, 10, 24));
    gfx_rrect(82, 110, 690, 260, 18, RGB(18, 16, 36), 240);
    gfx_rrect_outline(82, 110, 690, 260, 18, 3, RGB(235, 86, 62));
    gfx_text_c(&font_title, 427, 168, "COMMANDER KEEN 4 - ERREUR", RGB(255, 214, 72));
    gfx_text_c(&font_body, 427, 230, (msg && *msg) ? msg : "Erreur inconnue", RGB(255, 240, 220));
    char fb[64];
    snprintf(fb, sizeof fb, "Flash libre : %u Ko", (unsigned)(fs_size_kb() - fs_used_kb()));
    gfx_text_c(&font_small, 427, 274, fb, RGB(165, 210, 255));
    gfx_text_c(&font_body, 427, 334, "Appuyez sur [A] ou [HOME] pour revenir au menu", RGB(255, 224, 110));
    gfx_present_all();
    unsigned prev = wup_buttons();
    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev;
        prev = b;
        if (pr & (WUP_A | WUP_B | WUP_HOME)) break;
        wup_sleep(16);
    }
}

void wup_keen_quit(const char *msg) {
    wup_rumble(0);
    if (msg && *msg) {
        snprintf(quit_err_msg, sizeof quit_err_msg, "%s", msg);
        wup_log("[keen4] QUIT: ");
        wup_log(msg);
        wup_log("\n");
    } else {
        quit_err_msg[0] = '\0';
    }
    if (quit_jmp_armed) {
        longjmp(quit_jmp, 1);
    }
    exit(msg && *msg ? 1 : 0);
}

int wup_keen_ensure_data(void) {
    if (!wup_fs_ok()) {
        wup_keen_show_error("Filesystem LittleFS indisponible.");
        return -1;
    }
    const char *appd = wup_app_dir();
    char dir[128];
    snprintf(dir, sizeof dir, "%s", (appd && appd[0]) ? appd : "/apps/commander_keen_4");

    /* Ensure save directory exists */
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, resolved_savedir);

    /* Check if all 15 .CK4 files are already extracted with exact sizes */
    int missing = 0;
    for (int i = 0; i < ck4_count; i++) {
        char path[160];
        snprintf(path, sizeof path, "%s/%s", dir, ck4_entries[i].name);
        if (fs_filesize(path) != (int)ck4_entries[i].raw) missing++;
    }
    if (missing == 0) {
        snprintf(resolved_datadir, sizeof resolved_datadir, "%s", dir);
        return 0;
    }

    lfs_mkdir(&fs_lfs, "/apps");
    lfs_mkdir(&fs_lfs, dir);

    wup_screen();
    for (int i = 0; i < ck4_count; i++) {
        const ck4_entry_t *e = &ck4_entries[i];
        char path[160], sub[64];
        snprintf(path, sizeof path, "%s/%s", dir, e->name);

        gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(16, 36, 72), C24(8, 16, 34));
        gfx_rrect(112, 125, 630, 230, 18, RGB(14, 24, 48), 240);
        gfx_rrect_outline(112, 125, 630, 230, 18, 3, RGB(255, 206, 48));
        gfx_text_c(&font_title, 427, 178, "COMMANDER KEEN 4", RGB(255, 218, 64));
        gfx_text_c(&font_body, 427, 218, "Premier lancement : extraction Shareware (.CK4)", RGB(220, 236, 255));
        snprintf(sub, sizeof sub, "%s  (%d / %d)", e->name, i + 1, ck4_count);
        gfx_text_c(&font_small, 427, 254, sub, RGB(120, 235, 170));
        gfx_rrect(162, 282, 530, 24, 8, RGB(26, 44, 78), 256);
        int pw = ((i + 1) * 522) / ck4_count;
        gfx_rrect(166, 286, pw, 16, 6, RGB(46, 204, 113), 256);
        gfx_present_all();

        if (fs_filesize(path) == (int)e->raw) continue;

        uint8_t *buf = (uint8_t *)malloc(e->raw);
        if (!buf) {
            wup_keen_show_error("Memoire insuffisante pendant l'extraction .CK4");
            return -2;
        }
        unsigned out_len = e->raw;
        int ir = wup_inflate(buf, &out_len, ck4_blob + e->off, e->comp);
        if (ir != 0 || out_len != e->raw) {
            free(buf);
            wup_keen_show_error("Erreur de decompression des donnees .CK4");
            return -3;
        }
        int wr = fs_write(path, buf, out_len);
        free(buf);
        if (wr != (int)out_len) {
            char em[96];
            snprintf(em, sizeof em, "Ecriture impossible (%s, err=%d)", e->name, wr);
            wup_keen_show_error(em);
            return -4;
        }
    }

    snprintf(resolved_datadir, sizeof resolved_datadir, "%s", dir);
    return 0;
}

const char *wup_keen_datadir(void) {
    if (resolved_datadir[0]) return resolved_datadir;
    const char *appd = wup_app_dir();
    snprintf(resolved_datadir, sizeof resolved_datadir, "%s",
             (appd && appd[0]) ? appd : "/apps/commander_keen_4");
    return resolved_datadir;
}

const char *wup_keen_savedir(void) {
    return resolved_savedir;
}

int main(void) {
    t0_us = wup_us();
    const wup_handoff_t *ho = wup_handoff();
    audio_muted = (ho && (ho->ui & WUP_UI_SET) && (ho->ui & WUP_UI_QUIET)) ? 1 : 0;

    if (wup_keen_ensure_data() != 0) {
        return 0;
    }

    char *argv[] = {
        (char *)"omnispeak",
        (char *)"/EPISODE", (char *)"4",
        (char *)"/GAMEPATH", (char *)wup_keen_datadir(),
        (char *)"/USERPATH", (char *)wup_keen_savedir(),
        (char *)"/NOWAIT",
        NULL
    };
    int argc = 8;

    quit_jmp_armed = 1;
    if (setjmp(quit_jmp) == 0) {
        omnispeak_main(argc, argv);
    }
    quit_jmp_armed = 0;

    wup_rumble(0);
    if (quit_err_msg[0] && !large_rest_taken) {
        wup_keen_show_error(quit_err_msg);
    }
    return 0;
}
