/* draw2d.h: fast RGB565 2D primitives on top of libwup's gfx framebuffer (854x480). */
#pragma once
#include <stdint.h>
#include "gfx.h"

static inline void d2_px(int x, int y, px_t c, int a) {
    if ((unsigned)x >= GFX_W || (unsigned)y >= GFX_H) return;
    px_t *p = &gfx_fb()[y * GFX_W + x];
    *p = (a >= 256) ? c : gfx_mix(*p, c, a);
}

static inline void d2_hline(int x0, int x1, int y, px_t c, int a) {
    if ((unsigned)y >= GFX_H) return;
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (x1 < 0 || x0 >= GFX_W) return;
    if (x0 < 0) x0 = 0;
    if (x1 >= GFX_W) x1 = GFX_W - 1;
    px_t *row = &gfx_fb()[y * GFX_W];
    if (a >= 256) {
        for (int x = x0; x <= x1; x++) row[x] = c;
    } else {
        for (int x = x0; x <= x1; x++) row[x] = gfx_mix(row[x], c, a);
    }
}

/* Fast filled disc (integer midpoint/span, great for particles, bullets, trails) */
static inline void d2_disc(int cx, int cy, int r, px_t c, int a) {
    if (r <= 0) { d2_px(cx, cy, c, a); return; }
    if (cx + r < 0 || cx - r >= GFX_W || cy + r < 0 || cy - r >= GFX_H) return;
    int r2 = r * r;
    for (int dy = -r; dy <= r; dy++) {
        int y = cy + dy;
        if ((unsigned)y >= GFX_H) continue;
        int dx2 = r2 - dy * dy;
        int dx = 0;
        while ((dx + 1) * (dx + 1) <= dx2) dx++;
        d2_hline(cx - dx, cx + dx, y, c, a);
    }
}

/* Thick line segment drawn with spaced discs */
static inline void d2_line(int x0, int y0, int x1, int y1, int r, px_t c, int a) {
    int dx = x1 - x0, dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int steps = adx > ady ? adx : ady;
    if (steps == 0) { d2_disc(x0, y0, r, c, a); return; }
    int inc = r > 2 ? r / 2 : 1;
    for (int i = 0; i <= steps; i += inc) {
        int x = x0 + (dx * i) / steps;
        int y = y0 + (dy * i) / steps;
        d2_disc(x, y, r, c, a);
    }
    d2_disc(x1, y1, r, c, a);
}

/* Circle outline (ring) of outer radius r and thickness t */
static inline void d2_ring(int cx, int cy, int r, int t, px_t c, int a) {
    if (r <= 0 || t <= 0) return;
    int ro2 = r * r;
    int ri = r - t;
    int ri2 = ri > 0 ? ri * ri : 0;
    int y0 = cy - r < 0 ? -cy : -r;
    int y1 = cy + r >= GFX_H ? GFX_H - 1 - cy : r;
    int x0 = cx - r < 0 ? -cx : -r;
    int x1 = cx + r >= GFX_W ? GFX_W - 1 - cx : r;
    px_t *fb = gfx_fb();
    for (int dy = y0; dy <= y1; dy++) {
        px_t *row = &fb[(cy + dy) * GFX_W];
        int dy2 = dy * dy;
        for (int dx = x0; dx <= x1; dx++) {
            int d2 = dx * dx + dy2;
            if (d2 <= ro2 && d2 >= ri2) {
                int x = cx + dx;
                row[x] = (a >= 256) ? c : gfx_mix(row[x], c, a);
            }
        }
    }
}

/* Dotted line for aiming / trajectories */
static inline void d2_dotted_line(int x0, int y0, int x1, int y1, int step, int dot_r, px_t c, int a) {
    int dx = x1 - x0, dy = y1 - y0;
    int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
    int len = adx > ady ? adx : ady;
    if (len < 1 || step < 1) return;
    for (int i = step; i <= len; i += step) {
        int x = x0 + (dx * i) / len;
        int y = y0 + (dy * i) / len;
        d2_disc(x, y, dot_r, c, a);
    }
}
