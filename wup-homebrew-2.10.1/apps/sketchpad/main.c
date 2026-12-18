/* Sketchpad: carnet de dessin au stylet pour Wii U GamePad (854x480 RGB565).
 * Palette 12 couleurs, 4 tailles de pinceau, gomme, fond clair/sombre, annuler (1 niveau),
 * effacer, et sauvegarde en image BMP dans /photos/dessin_001.bmp. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wup.h"

WUP_APP("Sketchpad");

#define BAR_W  94
#define CAN_X  BAR_W
#define CAN_W  (GFX_W - BAR_W)   /* 760 */
#define CAN_H  GFX_H             /* 480 */

static const px_t PAL[12] = {
    RGB(20, 22, 26),    RGB(250, 250, 252), RGB(231, 76, 60),   RGB(243, 156, 18),
    RGB(241, 196, 15),  RGB(46, 204, 113),  RGB(0, 188, 212),   RGB(0, 150, 200),
    RGB(63, 81, 181),   RGB(142, 68, 173),  RGB(233, 30, 99),   RGB(121, 85, 72),
};
static const int SIZES[4] = { 2, 5, 10, 18 };

static px_t *canvas;    /* CAN_W * CAN_H */
static px_t *undo_buf;  /* CAN_W * CAN_H */
static int has_undo;
static int cur_col = 0, cur_sz = 1, eraser = 0, dark_bg = 0;
static char toast[32];
static uint32_t toast_until;
static uint32_t now_ms(void) { return wup_us() / 1000u; }

static px_t bg_color(void) { return dark_bg ? RGB(24, 28, 36) : RGB(252, 252, 250); }
static px_t active_color(void) { return eraser ? bg_color() : PAL[cur_col]; }

static void canvas_clear(void) {
    px_t c = bg_color();
    for (int i = 0; i < CAN_W * CAN_H; i++) canvas[i] = c;
}
static void save_undo(void) {
    if (!undo_buf) return;
    memcpy(undo_buf, canvas, (size_t)CAN_W * CAN_H * sizeof(px_t));
    has_undo = 1;
}
static void do_undo(void) {
    if (!undo_buf || !has_undo) return;
    memcpy(canvas, undo_buf, (size_t)CAN_W * CAN_H * sizeof(px_t));
    has_undo = 0;
}

static void stamp_disc(int cx, int cy, int r, px_t c) {
    int x0 = cx - r, x1 = cx + r, y0 = cy - r, y1 = cy + r;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= CAN_W) x1 = CAN_W - 1;
    if (y1 >= CAN_H) y1 = CAN_H - 1;
    int r2 = r * r;
    for (int y = y0; y <= y1; y++) {
        int dy = y - cy;
        px_t *row = canvas + y * CAN_W;
        for (int x = x0; x <= x1; x++) {
            int dx = x - cx;
            if (dx * dx + dy * dy <= r2) row[x] = c;
        }
    }
}
static void draw_stroke(int x0, int y0, int x1, int y1, int r, px_t c) {
    int dx = x1 - x0, dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int steps = adx > ady ? adx : ady;
    int step = r >= 6 ? r / 3 : 1;
    if (steps < 1) { stamp_disc(x1, y1, r, c); return; }
    for (int i = 0; i <= steps; i += step)
        stamp_disc(x0 + dx * i / steps, y0 + dy * i / steps, r, c);
    stamp_disc(x1, y1, r, c);
}

static int save_bmp(char *out_name, int cap) {
    if (!wup_fs_ok() || fs_size_kb() <= fs_used_kb() + 280) return -1;
    lfs_mkdir(&fs_lfs, "/photos");
    char path[48]; int idx = 1;
    for (; idx < 1000; idx++) {
        snprintf(path, sizeof path, "/photos/dessin_%03d.bmp", idx);
        if (fs_filesize(path) < 0) break;
    }
    if (idx >= 1000) return -2;
    /* 2x downsampled 380x240 24-bit BMP (~274 KB), fits cleanly in flash and views 2x in File Explorer */
    const uint32_t w = CAN_W / 2, h = CAN_H / 2;   /* 380 x 240 (380*3 = 1140, multiple of 4!) */
    const uint32_t img_sz = w * h * 3, file_sz = 54 + img_sz;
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
    uint8_t rowbuf[380 * 3];
    for (int y = (int)h - 1; !err && y >= 0; y--) {
        const px_t *src = canvas + (y * 2) * CAN_W;
        for (int x = 0; x < (int)w; x++) {
            uint16_t p = src[x * 2];
            rowbuf[x * 3 + 0] = (uint8_t)((p & 31) << 3);
            rowbuf[x * 3 + 1] = (uint8_t)(((p >> 5) & 63) << 2);
            rowbuf[x * 3 + 2] = (uint8_t)(((p >> 11) & 31) << 3);
        }
        err = fs_stream_write(rowbuf, sizeof rowbuf);
    }
    int ce = fs_stream_close();
    if (err || ce) { fs_remove(path); return -4; }
    snprintf(out_name, (size_t)cap, "dessin_%03d", idx);
    return 0;
}

static void draw_toolbar(void) {
    gfx_fill(0, 0, BAR_W, GFX_H, RGB(24, 28, 36));
    gfx_fill(BAR_W - 2, 0, 2, GFX_H, RGB(46, 54, 68));

    /* 12 palette swatches (2 cols x 6 rows) at y = 10..196 */
    for (int i = 0; i < 12; i++) {
        int col = i & 1, row = i >> 1;
        int x = 10 + col * 38, y = 10 + row * 31;
        gfx_rrect(x, y, 32, 25, 6, PAL[i], 256);
        if (!eraser && i == cur_col) gfx_rrect_outline(x - 2, y - 2, 36, 29, 7, 2, RGB(255, 255, 255));
    }

    /* 4 brush sizes at y = 204..238 */
    for (int i = 0; i < 4; i++) {
        int x = 8 + i * 20, y = 204;
        px_t bbg = (i == cur_sz) ? RGB(0, 150, 200) : RGB(42, 48, 60);
        gfx_rrect(x, y, 18, 32, 5, bbg, 256);
        int dr = i == 0 ? 2 : i == 1 ? 4 : i == 2 ? 6 : 7;
        gfx_circle(x + 9, y + 16, dr, RGB(255, 255, 255), 256);
    }

    /* Action buttons at y = 248..470 */
    const char *btns[6] = { "Gomme", dark_bg ? "Fond N" : "Fond B", "Annuler", "Effacer", "Sauver", "Quitter" };
    for (int i = 0; i < 6; i++) {
        int y = 248 + i * 37;
        px_t bg = (i == 0 && eraser) ? RGB(0, 150, 200)
                : (i == 4) ? RGB(38, 155, 92)
                : (i == 5) ? RGB(190, 56, 56)
                : RGB(42, 48, 60);
        gfx_rrect(8, y, BAR_W - 18, 31, 8, bg, 256);
        gfx_text_c(&font_small, (BAR_W - 2) / 2, y + 21, btns[i], RGB(245, 248, 252));
    }
}

static void render_all(void) {
    draw_toolbar();
    px_t *fb = gfx_fb();
    for (int y = 0; y < CAN_H; y++)
        memcpy(fb + y * GFX_W + CAN_X, canvas + y * CAN_W, (size_t)CAN_W * sizeof(px_t));
    if (toast[0] && (int32_t)(now_ms() - toast_until) < 0) {
        gfx_rrect(CAN_X + CAN_W - 230, 14, 214, 34, 10, RGB(22, 28, 36), 220);
        gfx_text_c(&font_small, CAN_X + CAN_W - 123, 36, toast, RGB(46, 204, 113));
    }
    gfx_present_all();
}

int main(void) {
    wup_screen();
    canvas = malloc((size_t)CAN_W * CAN_H * sizeof(px_t));
    undo_buf = malloc((size_t)CAN_W * CAN_H * sizeof(px_t));
    if (!canvas) return 1;
    canvas_clear();
    render_all();

    unsigned prev_b = wup_buttons();
    int was_down = 0, drawing = 0, lx = 0, ly = 0;

    for (;;) {
        unsigned b = wup_buttons(), pr = b & ~prev_b; prev_b = b;
        if (pr & WUP_HOME) break;
        int dirty = 0;

        if (pr & WUP_L) { cur_sz = (cur_sz + 3) & 3; dirty = 1; }
        if (pr & WUP_R) { cur_sz = (cur_sz + 1) & 3; dirty = 1; }
        if (pr & WUP_ZL) { eraser = 0; cur_col = (cur_col + 11) % 12; dirty = 1; }
        if (pr & WUP_ZR) { eraser = 0; cur_col = (cur_col + 1) % 12; dirty = 1; }
        if (pr & WUP_X) { do_undo(); dirty = 1; }
        if (pr & WUP_MINUS) { save_undo(); canvas_clear(); dirty = 1; }
        if (pr & WUP_Y) {
            char fn[24];
            if (!save_bmp(fn, sizeof fn)) snprintf(toast, sizeof toast, "OK: %s.bmp", fn);
            else snprintf(toast, sizeof toast, "Erreur sauvegarde");
            toast_until = now_ms() + 2500;
            dirty = 1;
        }

        int tx = 0, ty = 0, td = wup_touch(&tx, &ty);
        if (td) {
            if (!was_down) {
                if (tx < BAR_W) {
                    drawing = 0;
                    if (ty >= 10 && ty < 196) {
                        int col = (tx - 10) / 38, row = (ty - 10) / 31;
                        if (col >= 0 && col < 2 && row >= 0 && row < 6) {
                            cur_col = row * 2 + col; eraser = 0; dirty = 1;
                        }
                    } else if (ty >= 204 && ty < 240) {
                        int idx = (tx - 8) / 20;
                        if (idx >= 0 && idx < 4) { cur_sz = idx; dirty = 1; }
                    } else if (ty >= 248 && ty < 470) {
                        int act = (ty - 248) / 37;
                        if (act == 0) { eraser = !eraser; dirty = 1; }
                        else if (act == 1) { save_undo(); dark_bg = !dark_bg; canvas_clear(); dirty = 1; }
                        else if (act == 2) { do_undo(); dirty = 1; }
                        else if (act == 3) { save_undo(); canvas_clear(); dirty = 1; }
                        else if (act == 4) {
                            char fn[24];
                            if (!save_bmp(fn, sizeof fn)) snprintf(toast, sizeof toast, "OK: %s.bmp", fn);
                            else snprintf(toast, sizeof toast, "Erreur sauvegarde");
                            toast_until = now_ms() + 2500;
                            dirty = 1;
                        } else if (act == 5) break;
                    }
                } else {
                    save_undo();
                    drawing = 1;
                    lx = tx - CAN_X; ly = ty;
                    stamp_disc(lx, ly, SIZES[cur_sz], active_color());
                    dirty = 1;
                }
            } else if (drawing && tx >= CAN_X) {
                int cx = tx - CAN_X, cy = ty;
                if (cx != lx || cy != ly) {
                    draw_stroke(lx, ly, cx, cy, SIZES[cur_sz], active_color());
                    lx = cx; ly = cy;
                    dirty = 1;
                }
            }
        } else {
            drawing = 0;
        }
        was_down = td;

        if (toast[0] && (int32_t)(now_ms() - toast_until) >= 0) { toast[0] = 0; dirty = 1; }
        if (dirty) render_all();
        else wup_sleep(10);
    }

    free(undo_buf);
    free(canvas);
    return 0;
}
