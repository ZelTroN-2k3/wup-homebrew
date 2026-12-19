/* id_vl_wup.c: Native 8-bit paletted video backend (wup_screen8) for Commander Keen 4 on Wii U GamePad.
 *  - Supports 3 aspect modes cycled with MINUS:
 *      0: 768x480 (4:3 tall, full height)
 *      1: 854x480 (full screen 16:9)
 *      2: 640x400 (2x integer + classic EGA overscan border)
 *  - Claims extra 404 KB heap via wup_large_take_screen_rest() once 8-bit mode is active. */
#include <stdlib.h>
#include <string.h>

#include "wup.h"
#include "wup_keen.h"

#include "id_sd.h"
#include "id_us.h"
#include "id_vl.h"
#include "id_vl_private.h"
#include "ck_cross.h"

typedef struct VL_WUP_Surface {
    VL_SurfaceUsage use;
    int w, h;
    uint8_t *data;
} VL_WUP_Surface;

static uint8_t *fb8 = NULL;
static uint32_t fb8_stride = 864;
static int scale_mode = 0; /* 0: 768x480, 1: 854x480, 2: 640x400 + EGA border */
static int dst_x0, dst_y0, dst_w, dst_h;
static uint16_t lut_x[GFX_W];
static uint16_t lut_y[GFX_H];
static void *last_presented_surf = NULL;
static int last_scrl_x = 0, last_scrl_y = 0;

#define WUP_BORDER_IDX 16

static void fill_screen8_border(void) {
    if (!fb8) return;
    uint8_t bg = (scale_mode == 2) ? WUP_BORDER_IDX : 0;
    for (int y = 0; y < GFX_H; y++) {
        memset(fb8 + y * fb8_stride, bg, GFX_W);
    }
    wup_present8(0, GFX_H);
}

static void rebuild_scale_lut(void) {
    if (scale_mode == 0) {
        dst_w = 768; dst_h = 480;
    } else if (scale_mode == 1) {
        dst_w = GFX_W; dst_h = GFX_H;
    } else {
        dst_w = 640; dst_h = 400;
    }
    dst_x0 = (GFX_W - dst_w) / 2;
    dst_y0 = (GFX_H - dst_h) / 2;
    for (int x = 0; x < dst_w; x++) lut_x[x] = (uint16_t)((x * VL_EGAVGA_GFX_WIDTH) / dst_w);
    for (int y = 0; y < dst_h; y++) lut_y[y] = (uint16_t)((y * VL_EGAVGA_GFX_HEIGHT) / dst_h);
    fill_screen8_border();
}

static void VL_WUP_RefreshPaletteAndBorderColor(void *screen) {
    (void)screen;
    if (!fb8) return;
    for (int i = 0; i < 16; i++) {
        uint8_t idx = vl_emuegavgaadapter.palette[i] & 0x0F;
        uint32_t rgb = ((uint32_t)VL_EGARGBColorTable[idx][0] << 16)
                     | ((uint32_t)VL_EGARGBColorTable[idx][1] << 8)
                     |  (uint32_t)VL_EGARGBColorTable[idx][2];
        wup_palette(i, rgb);
    }
    uint8_t bidx = vl_emuegavgaadapter.bordercolor & 0x0F;
    uint32_t brgb = ((uint32_t)VL_EGARGBColorTable[bidx][0] << 16)
                  | ((uint32_t)VL_EGARGBColorTable[bidx][1] << 8)
                  |  (uint32_t)VL_EGARGBColorTable[bidx][2];
    wup_palette(WUP_BORDER_IDX, brgb);
}

static void VL_WUP_SetVideoMode(int mode) {
    if (mode == 0xD) {
        if (!fb8) {
            fb8 = wup_screen8();
            fb8_stride = wup_stride8();
            if (!wup_keen_is_large_rest_taken()) {
                wup_large_take_screen_rest();
                wup_keen_mark_large_rest_taken();
            }
            wup_palette(0, 0x000000);
            wup_palette(WUP_BORDER_IDX, 0x000000);
            rebuild_scale_lut();
        }
        VL_WUP_RefreshPaletteAndBorderColor(NULL);
    }
}

static void *VL_WUP_CreateSurface(int w, int h, VL_SurfaceUsage usage) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)malloc(sizeof(VL_WUP_Surface));
    if (!surf) Quit("VL_WUP_CreateSurface: Out of memory (struct)");
    surf->use = usage;
    surf->w = w;
    surf->h = h;
    surf->data = (uint8_t *)calloc((size_t)w * (size_t)h, 1);
    if (!surf->data) Quit("VL_WUP_CreateSurface: Out of memory (pixels)");
    return surf;
}

static void VL_WUP_DestroySurface(void *surface) {
    if (!surface) return;
    VL_WUP_Surface *surf = (VL_WUP_Surface *)surface;
    if (last_presented_surf == surface) last_presented_surf = NULL;
    free(surf->data);
    free(surf);
}

static long VL_WUP_GetSurfaceMemUse(void *surface) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)surface;
    return (long)surf->w * (long)surf->h;
}

static void VL_WUP_GetSurfaceDimensions(void *surface, int *w, int *h) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)surface;
    if (w) *w = surf->w;
    if (h) *h = surf->h;
}

static int VL_WUP_SurfacePGet(void *surface, int x, int y) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)surface;
    return surf->data[y * surf->w + x];
}

static void VL_WUP_SurfaceRect(void *dst_surface, int x, int y, int w, int h, int colour) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)dst_surface;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > surf->w) w = surf->w - x;
    if (y + h > surf->h) h = surf->h - y;
    if (w <= 0 || h <= 0) return;
    for (int _y = y; _y < y + h; ++_y) {
        memset(surf->data + _y * surf->w + x, colour, (size_t)w);
    }
}

static void VL_WUP_SurfaceRect_PM(void *dst_surface, int x, int y, int w, int h, int colour, int mapmask) {
    mapmask &= 0xF;
    colour &= mapmask;
    VL_WUP_Surface *surf = (VL_WUP_Surface *)dst_surface;
    for (int _y = y; _y < y + h; ++_y) {
        uint8_t *row = surf->data + _y * surf->w;
        for (int _x = x; _x < x + w; ++_x) {
            row[_x] = (uint8_t)((row[_x] & ~mapmask) | colour);
        }
    }
}

static void VL_WUP_SurfaceToSurface(void *src_surface, void *dst_surface, int x, int y, int sx, int sy, int sw, int sh) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)src_surface;
    VL_WUP_Surface *dest = (VL_WUP_Surface *)dst_surface;
    for (int _y = 0; _y < sh; ++_y) {
        memcpy(dest->data + (y + _y) * dest->w + x,
               surf->data + (sy + _y) * surf->w + sx, (size_t)sw);
    }
}

static void VL_WUP_SurfaceToSelf(void *surface, int x, int y, int sx, int sy, int sw, int sh) {
    VL_WUP_Surface *srf = (VL_WUP_Surface *)surface;
    if (sy > y) {
        for (int yi = 0; yi < sh; ++yi) {
            memmove(srf->data + (yi + y) * srf->w + x,
                    srf->data + (sy + yi) * srf->w + sx, (size_t)sw);
        }
    } else {
        for (int yi = sh - 1; yi >= 0; --yi) {
            memmove(srf->data + (yi + y) * srf->w + x,
                    srf->data + (sy + yi) * srf->w + sx, (size_t)sw);
        }
    }
}

static void VL_WUP_UnmaskedToSurface(void *src, void *dst_surface, int x, int y, int w, int h) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)dst_surface;
    VL_UnmaskedToPAL8(src, surf->data, x, y, surf->w, w, h);
}

static void VL_WUP_UnmaskedToSurface_PM(void *src, void *dst_surface, int x, int y, int w, int h, int mapmask) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)dst_surface;
    VL_UnmaskedToPAL8_PM(src, surf->data, x, y, surf->w, w, h, mapmask);
}

static void VL_WUP_MaskedToSurface(void *src, void *dst_surface, int x, int y, int w, int h) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)dst_surface;
    VL_MaskedToPAL8(src, surf->data, x, y, surf->w, w, h);
}

static void VL_WUP_MaskedBlitToSurface(void *src, void *dst_surface, int x, int y, int w, int h) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)dst_surface;
    VL_MaskedBlitClipToPAL8(src, surf->data, x, y, surf->w, w, h, surf->w, surf->h);
}

static void VL_WUP_BitToSurface(void *src, void *dst_surface, int x, int y, int w, int h, int colour) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)dst_surface;
    VL_1bppToPAL8(src, surf->data, x, y, surf->w, w, h, colour);
}

static void VL_WUP_BitToSurface_PM(void *src, void *dst_surface, int x, int y, int w, int h, int colour, int mapmask) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)dst_surface;
    VL_1bppToPAL8_PM(src, surf->data, x, y, surf->w, w, h, colour, mapmask);
}

static void VL_WUP_BitXorWithSurface(void *src, void *dst_surface, int x, int y, int w, int h, int colour) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)dst_surface;
    VL_1bppXorWithPAL8(src, surf->data, x, y, surf->w, w, h, colour);
}

static void VL_WUP_BitBlitToSurface(void *src, void *dst_surface, int x, int y, int w, int h, int colour) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)dst_surface;
    VL_1bppBlitToPAL8(src, surf->data, x, y, surf->w, w, h, colour);
}

static void VL_WUP_BitInvBlitToSurface(void *src, void *dst_surface, int x, int y, int w, int h, int colour) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)dst_surface;
    VL_1bppInvBlitClipToPAL8(src, surf->data, x, y, surf->w, w, h, surf->w, surf->h, colour);
}

static int VL_WUP_GetActiveBufferId(void *surface) { (void)surface; return 0; }
static int VL_WUP_GetNumBuffers(void *surface) { (void)surface; return 1; }
static void VL_WUP_SyncBuffers(void *surface) { (void)surface; }
static void VL_WUP_UpdateRect(void *surface, int x, int y, int w, int h) {
    (void)surface; (void)x; (void)y; (void)w; (void)h;
}

static void VL_WUP_ScrollSurface(void *surface, int x, int y) {
    VL_WUP_Surface *surf = (VL_WUP_Surface *)surface;
    int dx = 0, dy = 0, sx = 0, sy = 0;
    int w = surf->w - CK_Cross_max(x, -x), h = surf->h - CK_Cross_max(y, -y);
    if (x > 0) { dx = 0; sx = x; } else { dx = -x; sx = 0; }
    if (y > 0) { dy = 0; sy = y; } else { dy = -y; sy = 0; }
    VL_WUP_SurfaceToSelf(surface, dx, dy, sx, sy, w, h);
}

static void VL_WUP_Present(void *surface, int scrlX, int scrlY, bool singleBuffered) {
    (void)singleBuffered;
    if (!fb8 || !surface) return;
    VL_WUP_Surface *surf = (VL_WUP_Surface *)surface;
    if (!surf->data) return;

    last_presented_surf = surface;
    last_scrl_x = scrlX;
    last_scrl_y = scrlY;

    if (scrlX < 0) scrlX = 0;
    if (scrlY < 0) scrlY = 0;
    if (scrlX + VL_EGAVGA_GFX_WIDTH > surf->w) scrlX = surf->w - VL_EGAVGA_GFX_WIDTH;
    if (scrlY + VL_EGAVGA_GFX_HEIGHT > surf->h) scrlY = surf->h - VL_EGAVGA_GFX_HEIGHT;
    if (scrlX < 0) scrlX = 0;
    if (scrlY < 0) scrlY = 0;

    const uint8_t *base = surf->data + scrlY * surf->w + scrlX;
    int sp = surf->w;
    int prev_sy = -1;
    uint8_t *prev_row = NULL;

    for (int y = 0; y < dst_h; y++) {
        uint8_t *dst = fb8 + (dst_y0 + y) * fb8_stride + dst_x0;
        int sy = lut_y[y];
        if (sy == prev_sy && prev_row) {
            memcpy(dst, prev_row, (size_t)dst_w);
        } else {
            const uint8_t *srow = base + sy * sp;
            for (int x = 0; x < dst_w; x++) dst[x] = srow[lut_x[x]];
            prev_sy = sy;
            prev_row = dst;
        }
    }
    wup_present8(dst_y0, dst_h);
}

void wup_keen_cycle_aspect(void) {
    scale_mode = (scale_mode + 1) % 3;
    rebuild_scale_lut();
    if (last_presented_surf) {
        VL_WUP_Present(last_presented_surf, last_scrl_x, last_scrl_y, true);
    }
}

static void VL_WUP_FlushParams(void) {}

static void VL_WUP_WaitVBLs(int vbls) {
    wup_keen_update_rumble();
    if (vbls <= 0) {
        wup_sleep(1);
        return;
    }
    int ms = (vbls * 1000) / 70;
    if (ms < 1) ms = 1;
    wup_sleep(ms);
}

VL_Backend vl_wup_backend = {
    /*.setVideoMode =*/ &VL_WUP_SetVideoMode,
    /*.createSurface =*/ &VL_WUP_CreateSurface,
    /*.destroySurface =*/ &VL_WUP_DestroySurface,
    /*.getSurfaceMemUse =*/ &VL_WUP_GetSurfaceMemUse,
    /*.getSurfaceDimensions =*/ &VL_WUP_GetSurfaceDimensions,
    /*.refreshPaletteAndBorderColor =*/ &VL_WUP_RefreshPaletteAndBorderColor,
    /*.surfacePGet =*/ &VL_WUP_SurfacePGet,
    /*.surfaceRect =*/ &VL_WUP_SurfaceRect,
    /*.surfaceRect_PM =*/ &VL_WUP_SurfaceRect_PM,
    /*.surfaceToSurface =*/ &VL_WUP_SurfaceToSurface,
    /*.surfaceToSelf =*/ &VL_WUP_SurfaceToSelf,
    /*.unmaskedToSurface =*/ &VL_WUP_UnmaskedToSurface,
    /*.unmaskedToSurface_PM =*/ &VL_WUP_UnmaskedToSurface_PM,
    /*.maskedToSurface =*/ &VL_WUP_MaskedToSurface,
    /*.maskedBlitToSurface =*/ &VL_WUP_MaskedBlitToSurface,
    /*.bitToSurface =*/ &VL_WUP_BitToSurface,
    /*.bitToSurface_PM =*/ &VL_WUP_BitToSurface_PM,
    /*.bitXorWithSurface =*/ &VL_WUP_BitXorWithSurface,
    /*.bitBlitToSurface =*/ &VL_WUP_BitBlitToSurface,
    /*.bitInvBlitToSurface =*/ &VL_WUP_BitInvBlitToSurface,
    /*.scrollSurface =*/ &VL_WUP_ScrollSurface,
    /*.present =*/ &VL_WUP_Present,
    /*.getActiveBufferId =*/ &VL_WUP_GetActiveBufferId,
    /*.getNumBuffers =*/ &VL_WUP_GetNumBuffers,
    /*.syncBuffers =*/ &VL_WUP_SyncBuffers,
    /*.updateRect =*/ &VL_WUP_UpdateRect,
    /*.flushParams =*/ &VL_WUP_FlushParams,
    /*.waitVBLs =*/ &VL_WUP_WaitVBLs
};

VL_Backend *VL_Impl_GetBackend(void) {
    return &vl_wup_backend;
}
