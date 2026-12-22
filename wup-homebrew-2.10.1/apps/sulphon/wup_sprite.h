#pragma once
/* wup_sprite.h — Lightweight TFT_eSprite-compatible 160x128 RGB565 renderer for Wii U GamePad (libwup).
 * Stores pixels byte-swapped (big-endian RGB565) identically to TFT_eSPI so Sulphon's direct framebuffer
 * routines (fbBlend, faceLife, s_builder bdPx) run unmodified at 60 FPS! */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <algorithm>

#define TL_DATUM 0
#define TC_DATUM 1
#define TR_DATUM 2
#define ML_DATUM 3
#define MC_DATUM 4
#define MR_DATUM 5
#define BL_DATUM 6
#define BC_DATUM 7
#define BR_DATUM 8

static inline uint16_t bswap16(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }

static inline int isqrt32(int n) {
    if (n <= 0) return 0;
    uint32_t x = (uint32_t)n, res = 0, bit = 1u << 30;
    while (bit > x) bit >>= 2;
    while (bit != 0) {
        if (x >= res + bit) { x -= res + bit; res = (res >> 1) + bit; }
        else res >>= 1;
        bit >>= 2;
    }
    return (int)res;
}

static inline uint16_t rgb565_alpha(uint8_t a, uint16_t fg, uint16_t bg) {
    if (a >= 252) return fg;
    if (a <= 3) return bg;
    uint32_t f = (fg | ((uint32_t)fg << 16)) & 0x07E0F81Fu;
    uint32_t b = (bg | ((uint32_t)bg << 16)) & 0x07E0F81Fu;
    uint32_t r = ((((f - b) * (uint32_t)(a >> 3)) >> 5) + b) & 0x07E0F81Fu;
    return (uint16_t)(r | (r >> 16));
}

/* Compact 5x7 ASCII bitmap font (chars 32..126) */
static const uint8_t WUP_FONT5X7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x14,0x08,0x3E,0x08,0x14},{0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
    {0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x49,0x49,0x7A},
    {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},{0x00,0x7F,0x41,0x41,0x00},
    {0x02,0x04,0x08,0x10,0x20},{0x00,0x41,0x41,0x7F,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},
    {0x00,0x01,0x02,0x04,0x00},{0x20,0x54,0x54,0x54,0x78},{0x7F,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x20},
    {0x38,0x44,0x44,0x48,0x7F},{0x38,0x54,0x54,0x54,0x18},{0x08,0x7E,0x09,0x01,0x02},{0x0C,0x52,0x52,0x52,0x3E},
    {0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x20,0x40,0x44,0x3D,0x00},{0x7F,0x10,0x28,0x44,0x00},
    {0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
    {0x7C,0x14,0x14,0x14,0x08},{0x08,0x14,0x14,0x18,0x7C},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
    {0x04,0x3F,0x44,0x40,0x20},{0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},
    {0x44,0x28,0x10,0x28,0x44},{0x0C,0x50,0x50,0x50,0x3C},{0x44,0x64,0x54,0x4C,0x44},{0x00,0x08,0x36,0x41,0x00},
    {0x00,0x00,0x7F,0x00,0x00},{0x00,0x41,0x36,0x08,0x00},{0x08,0x04,0x08,0x10,0x08}
};

class TFT_eSPI {
public:
    bool getSwapBytes() const { return false; }
    void setSwapBytes(bool) {}
    void startWrite() {}
    void endWrite() {}
    void pushImage(int, int, int, int, uint16_t*) {}
};

class TFT_eSprite {
public:
    uint16_t* buf = nullptr;
    int bw = 0, bh = 0;
    int vx = 0, vy = 0, vw = 0, vh = 0;
    bool vdatum = false;
    uint8_t font = 1;
    uint8_t datum = TL_DATUM;
    uint16_t fgColor = 0xFFFF;
    uint8_t colorDepth = 16;

    explicit TFT_eSprite(TFT_eSPI* = nullptr) {}
    ~TFT_eSprite() { deleteSprite(); }

    void setColorDepth(uint8_t d) { colorDepth = d; }
    void* createSprite(int w, int h) {
        deleteSprite();
        bw = w; bh = h;
        buf = (uint16_t*)calloc((size_t)w * (size_t)h, sizeof(uint16_t));
        resetViewport();
        return buf;
    }
    void deleteSprite() {
        if (buf) { free(buf); buf = nullptr; }
        bw = bh = 0;
    }
    void* getPointer() { return buf; }
    void fillSprite(uint16_t c) {
        if (!buf) return;
        uint16_t sw = bswap16(c);
        int n = bw * bh;
        for (int i = 0; i < n; i++) buf[i] = sw;
    }
    void pushSprite(int, int) {}

    void setViewport(int x, int y, int w, int h, bool d = true) {
        vx = x; vy = y; vw = w; vh = h; vdatum = d;
    }
    void resetViewport() { vx = 0; vy = 0; vw = bw; vh = bh; vdatum = false; }

    inline int ox() const { return vdatum ? vx : 0; }
    inline int oy() const { return vdatum ? vy : 0; }
    inline int cx0() const { return std::max(0, vx); }
    inline int cy0() const { return std::max(0, vy); }
    inline int cx1() const { return std::min(bw, vx + vw); }
    inline int cy1() const { return std::min(bh, vy + vh); }

    uint16_t alphaBlend(uint8_t a, uint16_t fg, uint16_t bg) const { return rgb565_alpha(a, fg, bg); }

    inline void putAbs(int x, int y, uint16_t c) {
        if (!buf || x < cx0() || x >= cx1() || y < cy0() || y >= cy1()) return;
        buf[y * bw + x] = bswap16(c);
    }
    inline void blendAbs(int x, int y, uint16_t c, uint8_t a) {
        if (!buf || a < 4 || x < cx0() || x >= cx1() || y < cy0() || y >= cy1()) return;
        uint16_t* p = buf + y * bw + x;
        if (a >= 252) { *p = bswap16(c); return; }
        uint16_t bg = bswap16(*p);
        *p = bswap16(rgb565_alpha(a, c, bg));
    }
    inline uint16_t getAbs(int x, int y) const {
        if (!buf || x < 0 || x >= bw || y < 0 || y >= bh) return 0;
        return bswap16(buf[y * bw + x]);
    }

    void drawPixel(int x, int y, uint16_t c) { putAbs(x + ox(), y + oy(), c); }
    uint16_t readPixel(int x, int y) const { return getAbs(x + ox(), y + oy()); }

    void drawFastHLine(int x, int y, int w, uint16_t c) {
        if (!buf || w <= 0) return;
        int ax = x + ox(), ay = y + oy();
        if (ay < cy0() || ay >= cy1()) return;
        int x0 = std::max(ax, cx0()), x1 = std::min(ax + w, cx1());
        if (x0 >= x1) return;
        uint16_t sw = bswap16(c);
        uint16_t* row = buf + ay * bw + x0;
        for (int i = 0; i < x1 - x0; i++) row[i] = sw;
    }
    void drawFastVLine(int x, int y, int h, uint16_t c) {
        if (!buf || h <= 0) return;
        int ax = x + ox(), ay = y + oy();
        if (ax < cx0() || ax >= cx1()) return;
        int y0 = std::max(ay, cy0()), y1 = std::min(ay + h, cy1());
        uint16_t sw = bswap16(c);
        for (int yy = y0; yy < y1; yy++) buf[yy * bw + ax] = sw;
    }
    void fillRect(int x, int y, int w, int h, uint16_t c) {
        if (!buf || w <= 0 || h <= 0) return;
        int x0 = std::max(x + ox(), cx0()), y0 = std::max(y + oy(), cy0());
        int x1 = std::min(x + ox() + w, cx1()), y1 = std::min(y + oy() + h, cy1());
        if (x0 >= x1 || y0 >= y1) return;
        uint16_t sw = bswap16(c);
        for (int yy = y0; yy < y1; yy++) {
            uint16_t* row = buf + yy * bw + x0;
            for (int i = 0; i < x1 - x0; i++) row[i] = sw;
        }
    }
    void fillRectVGradient(int x, int y, int w, int h, uint16_t cTop, uint16_t cBot) {
        if (h <= 0 || w <= 0) return;
        for (int j = 0; j < h; j++) {
            uint8_t a = (h > 1) ? (uint8_t)(j * 255 / (h - 1)) : 0;
            drawFastHLine(x, y + j, w, rgb565_alpha(a, cBot, cTop));
        }
    }
    void drawRect(int x, int y, int w, int h, uint16_t c) {
        drawFastHLine(x, y, w, c);
        drawFastHLine(x, y + h - 1, w, c);
        drawFastVLine(x, y, h, c);
        drawFastVLine(x + w - 1, y, h, c);
    }
    void drawLine(float fx0, float fy0, float fx1, float fy1, uint16_t c) {
        int x0 = (int)roundf(fx0), y0 = (int)roundf(fy0), x1 = (int)roundf(fx1), y1 = (int)roundf(fy1);
        int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
        int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
        int err = dx + dy;
        for (;;) {
            drawPixel(x0, y0, c);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }
    void drawCircle(int cx, int cy, int r, uint16_t c) {
        int x = r, y = 0, err = 1 - r;
        while (x >= y) {
            drawPixel(cx + x, cy + y, c); drawPixel(cx + y, cy + x, c);
            drawPixel(cx - y, cy + x, c); drawPixel(cx - x, cy + y, c);
            drawPixel(cx - x, cy - y, c); drawPixel(cx - y, cy - x, c);
            drawPixel(cx + y, cy - x, c); drawPixel(cx + x, cy - y, c);
            y++;
            if (err < 0) err += 2 * y + 1;
            else { x--; err += 2 * (y - x + 1); }
        }
    }
    void drawEllipse(int cx, int cy, int rx, int ry, uint16_t c) {
        if (rx <= 0 || ry <= 0) return;
        int64_t rx2 = (int64_t)rx * rx, ry2 = (int64_t)ry * ry;
        int64_t twoRx2 = 2 * rx2, twoRy2 = 2 * ry2;
        int x = 0, y = ry;
        int64_t px = 0, py = twoRx2 * y;
        int64_t p = ry2 - rx2 * ry + (rx2 >> 2);
        while (px < py) {
            drawPixel(cx + x, cy + y, c); drawPixel(cx - x, cy + y, c);
            drawPixel(cx + x, cy - y, c); drawPixel(cx - x, cy - y, c);
            x++; px += twoRy2;
            if (p < 0) p += ry2 + px;
            else { y--; py -= twoRx2; p += ry2 + px - py; }
        }
        p = (int64_t)(ry2 * (2 * x + 1) * (2 * x + 1) / 4) + rx2 * (int64_t)(y - 1) * (y - 1) - rx2 * ry2;
        while (y >= 0) {
            drawPixel(cx + x, cy + y, c); drawPixel(cx - x, cy + y, c);
            drawPixel(cx + x, cy - y, c); drawPixel(cx - x, cy - y, c);
            y--; py -= twoRx2;
            if (p > 0) p += rx2 - py;
            else { x++; px += twoRy2; p += rx2 - py + px; }
        }
    }
    void fillTriangle(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c) {
        int ix0 = (int)roundf(x0), iy0 = (int)roundf(y0);
        int ix1 = (int)roundf(x1), iy1 = (int)roundf(y1);
        int ix2 = (int)roundf(x2), iy2 = (int)roundf(y2);
        if (iy0 > iy1) { std::swap(iy0, iy1); std::swap(ix0, ix1); }
        if (iy1 > iy2) { std::swap(iy1, iy2); std::swap(ix1, ix2); }
        if (iy0 > iy1) { std::swap(iy0, iy1); std::swap(ix0, ix1); }
        if (iy0 == iy2) return;
        for (int y = iy0; y <= iy2; y++) {
            int xa = ix0 + (ix2 - ix0) * (y - iy0) / (iy2 - iy0);
            int xb;
            if (y < iy1) xb = (iy1 == iy0) ? ix1 : ix0 + (ix1 - ix0) * (y - iy0) / (iy1 - iy0);
            else         xb = (iy2 == iy1) ? ix1 : ix1 + (ix2 - ix1) * (y - iy1) / (iy2 - iy1);
            if (xa > xb) std::swap(xa, xb);
            drawFastHLine(xa, y, xb - xa + 1, c);
        }
    }
    void drawRoundRect(int x, int y, int w, int h, int r, uint16_t c) {
        if (w <= 0 || h <= 0) return;
        r = std::min(r, std::min(w, h) / 2);
        drawFastHLine(x + r, y, w - 2 * r, c);
        drawFastHLine(x + r, y + h - 1, w - 2 * r, c);
        drawFastVLine(x, y + r, h - 2 * r, c);
        drawFastVLine(x + w - 1, y + r, h - 2 * r, c);
        for (int a = 0; a <= r; a++) {
            int b = (int)roundf(sqrtf((float)(r * r - a * a)));
            drawPixel(x + r - a, y + r - b, c); drawPixel(x + r - b, y + r - a, c);
            drawPixel(x + w - 1 - r + a, y + r - b, c); drawPixel(x + w - 1 - r + b, y + r - a, c);
            drawPixel(x + r - a, y + h - 1 - r + b, c); drawPixel(x + r - b, y + h - 1 - r + a, c);
            drawPixel(x + w - 1 - r + a, y + h - 1 - r + b, c); drawPixel(x + w - 1 - r + b, y + h - 1 - r + a, c);
        }
    }
    void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) {
        fillSmoothRoundRect(x, y, w, h, r, c);
    }
    void fillSmoothRoundRect(float fx, float fy, float fw, float fh, float fr, uint16_t fg, uint16_t = 0) {
        int x = (int)roundf(fx), y = (int)roundf(fy), w = (int)roundf(fw), h = (int)roundf(fh);
        if (!buf || w <= 0 || h <= 0) return;
        float r = std::min(fr, std::min((float)w, (float)h) * 0.5f);
        if (r < 0.5f) { fillRect(x, y, w, h, fg); return; }
        int ax = x + ox(), ay = y + oy();
        int x0 = std::max(ax, cx0()), x1 = std::min(ax + w, cx1());
        int y0 = std::max(ay, cy0()), y1 = std::min(ay + h, cy1());
        if (x0 >= x1 || y0 >= y1) return;
        int r16 = (int)roundf(r * 16.f);
        int rx0 = ax * 16 + r16, rx1 = (ax + w) * 16 - r16;
        int ry0 = ay * 16 + r16, ry1 = (ay + h) * 16 - r16;
        int ro = r16 + 8, ri = (r16 > 8) ? (r16 - 8) : 0;
        int ro2 = ro * ro, ri2 = ri * ri, span = std::max(1, ro2 - ri2);
        uint16_t sw = bswap16(fg);
        for (int py = y0; py < y1; py++) {
            int py16 = py * 16 + 8;
            int cy = (py16 < ry0) ? (ry0 - py16) : (py16 > ry1) ? (py16 - ry1) : 0;
            uint16_t* row = buf + py * bw;
            if (cy == 0) {
                for (int px = x0; px < x1; px++) row[px] = sw;
                continue;
            }
            int cy2 = cy * cy;
            for (int px = x0; px < x1; px++) {
                int px16 = px * 16 + 8;
                int cx = (px16 < rx0) ? (rx0 - px16) : (px16 > rx1) ? (px16 - rx1) : 0;
                if (cx == 0) { row[px] = sw; continue; }
                int d2 = cx * cx + cy2;
                if (d2 <= ri2) row[px] = sw;
                else if (d2 < ro2) {
                    int a = (ro2 - d2) * 255 / span;
                    if (a > 3) blendAbs(px, py, fg, (uint8_t)a);
                }
            }
        }
    }
    void fillSmoothCircle(float fcx, float fcy, float r, uint16_t fg, uint16_t = 0) {
        if (!buf || r <= 0.f) return;
        float acx = fcx + ox(), acy = fcy + oy();
        int x0 = std::max((int)floorf(acx - r - 1.f), cx0());
        int x1 = std::min((int)ceilf(acx + r + 1.f), cx1() - 1);
        int y0 = std::max((int)floorf(acy - r - 1.f), cy0());
        int y1 = std::min((int)ceilf(acy + r + 1.f), cy1() - 1);
        if (x0 > x1 || y0 > y1) return;
        int cx16 = (int)roundf(acx * 16.f), cy16 = (int)roundf(acy * 16.f);
        int r16 = (int)roundf(r * 16.f);
        int ro = r16 + 8, ri = (r16 > 8) ? (r16 - 8) : 0;
        int ro2 = ro * ro, ri2 = ri * ri, span = std::max(1, ro2 - ri2);
        uint16_t sw = bswap16(fg);
        for (int py = y0; py <= y1; py++) {
            int dy = (py * 16 + 8) - cy16;
            int dy2 = dy * dy;
            if (dy2 >= ro2) continue;
            uint16_t* row = buf + py * bw;
            int dx = (x0 * 16 + 8) - cx16;
            for (int px = x0; px <= x1; px++, dx += 16) {
                int d2 = dx * dx + dy2;
                if (d2 <= ri2) row[px] = sw;
                else if (d2 < ro2) {
                    int a = (ro2 - d2) * 255 / span;
                    if (a > 3) blendAbs(px, py, fg, (uint8_t)a);
                }
            }
        }
    }
    void drawSmoothCircle(float fcx, float fcy, float r, uint16_t fg, uint16_t = 0) {
        if (!buf || r <= 0.f) return;
        drawSmoothArc((int)roundf(fcx), (int)roundf(fcy), (int)roundf(r + 0.5f), std::max(0, (int)roundf(r - 0.5f)), 0, 360, fg);
    }
    void drawSpot(float cx, float cy, float r, uint32_t fg, uint32_t bg = 0) {
        fillSmoothCircle(cx, cy, r, (uint16_t)fg, (uint16_t)bg);
    }
    void drawWideLine(float ax, float ay, float bx, float by, float wd, uint32_t fg, uint32_t = 0) {
        if (!buf) return;
        float r = wd * 0.5f;
        float aax = ax + ox(), aay = ay + oy(), abx = bx + ox(), aby = by + oy();
        int x0 = std::max((int)floorf(std::min(aax, abx) - r - 1.f), cx0());
        int x1 = std::min((int)ceilf(std::max(aax, abx) + r + 1.f), cx1() - 1);
        int y0 = std::max((int)floorf(std::min(aay, aby) - r - 1.f), cy0());
        int y1 = std::min((int)ceilf(std::max(aay, aby) + r + 1.f), cy1() - 1);
        if (x0 > x1 || y0 > y1) return;
        int ax16 = (int)roundf(aax * 16.f), ay16 = (int)roundf(aay * 16.f);
        int bx16 = (int)roundf(abx * 16.f), by16 = (int)roundf(aby * 16.f);
        int dx = bx16 - ax16, dy = by16 - ay16;
        int64_t l2 = (int64_t)dx * dx + (int64_t)dy * dy;
        int64_t invL2 = (l2 > 0) ? ((1LL << 36) / l2) : 0;
        int r16 = (int)roundf(r * 16.f);
        int ro = r16 + 8, ri = (r16 > 8) ? (r16 - 8) : 0;
        int ro2 = ro * ro, ri2 = ri * ri, span = std::max(1, ro2 - ri2);
        uint16_t fg16 = (uint16_t)fg, sw = bswap16(fg16);
        for (int py = y0; py <= y1; py++) {
            int qy = (py * 16 + 8) - ay16;
            int64_t qyDy = (int64_t)qy * dy;
            uint16_t* row = buf + py * bw;
            int qx = (x0 * 16 + 8) - ax16;
            for (int px = x0; px <= x1; px++, qx += 16) {
                int t12 = 0;
                if (invL2) {
                    int64_t dot = (int64_t)qx * dx + qyDy;
                    if (dot <= 0) t12 = 0;
                    else if (dot >= l2) t12 = 4096;
                    else t12 = (int)((dot * invL2) >> 24);
                }
                int ex = qx - ((dx * t12) >> 12);
                int ey = qy - ((dy * t12) >> 12);
                int d2 = ex * ex + ey * ey;
                if (d2 <= ri2) row[px] = sw;
                else if (d2 < ro2) {
                    int a = (ro2 - d2) * 255 / span;
                    if (a > 3) blendAbs(px, py, fg16, (uint8_t)a);
                }
            }
        }
    }
    /* TFT_eSPI drawSmoothArc convention: 0 deg = 6 o'clock (bottom), increasing clockwise!
     * Pure integer fixed-point annulus + 2D half-plane test (zero sqrtf / atan2f per pixel). */
    void drawSmoothArc(int fcx, int fcy, int r, int ir, uint32_t sa, uint32_t ea, uint32_t fg, uint32_t = 0, bool = false) {
        if (!buf || r <= 0 || r <= ir) return;
        bool full = (sa == 0 && ea >= 360) || (ea > sa && (ea - sa) >= 360);
        int span = 360;
        if (!full) {
            uint32_t sMod = sa % 360;
            uint32_t eMod = ea % 360;
            if (ea == 360 && sa < 360) span = (int)(360 - sMod);
            else span = (int)((eMod + 360 - sMod) % 360);
            if (span <= 0) return;
            if (span >= 360) full = true;
        }
        int acx = fcx + ox(), acy = fcy + oy();
        int x0 = std::max(acx - r - 1, cx0());
        int x1 = std::min(acx + r + 1, cx1() - 1);
        int y0 = std::max(acy - r - 1, cy0());
        int y1 = std::min(acy + r + 1, cy1() - 1);
        if (x0 > x1 || y0 > y1) return;

        int sc = 0, ss = 0, ec = 0, es = 0;
        bool reflex = (span > 180);
        if (!full) {
            float sRad = (float)(sa % 360) * 0.0174532925f;
            float eRad = (float)(ea % 360) * 0.0174532925f;
            sc = (int)roundf(cosf(sRad) * 4096.f);
            ss = (int)roundf(sinf(sRad) * 4096.f);
            ec = (int)roundf(cosf(eRad) * 4096.f);
            es = (int)roundf(sinf(eRad) * 4096.f);
        }

        int ro = 2 * r + 1, ro_in = std::max(0, 2 * r - 1);
        int ri = std::max(0, 2 * ir - 1), ri_out = 2 * ir + 1;
        int ro2 = ro * ro, ro_in2 = ro_in * ro_in;
        int ri2 = ri * ri, ri_out2 = ri_out * ri_out;
        int roSpan = std::max(1, ro2 - ro_in2);
        int riSpan = std::max(1, ri_out2 - ri2);
        uint16_t fg16 = (uint16_t)fg, swFg = bswap16(fg16);

        auto drawSpan = [&](int py, uint16_t* row, int dy, int dy2, int sx0, int sx1) {
            int dx = 2 * (sx0 - acx) + 1;
            if (full) {
                for (int px = sx0; px <= sx1; px++, dx += 2) {
                    int d2 = dx * dx + dy2;
                    if (d2 > ro2 || d2 < ri2) continue;
                    if (d2 <= ro_in2 && d2 >= ri_out2) { row[px] = swFg; continue; }
                    int a = 255;
                    if (d2 > ro_in2) { int aO = (ro2 - d2) * 255 / roSpan; if (aO < a) a = aO; }
                    if (d2 < ri_out2) { int aI = (d2 - ri2) * 255 / riSpan; if (aI < a) a = aI; }
                    if (a > 3) blendAbs(px, py, fg16, (uint8_t)a);
                }
            } else {
                int sVal = -dx * sc - dy * ss;
                int eVal = -dx * ec - dy * es;
                int dS = -2 * sc, dE = -2 * ec;
                for (int px = sx0; px <= sx1; px++, dx += 2, sVal += dS, eVal += dE) {
                    bool in = reflex ? (sVal >= 0 || eVal <= 0) : (sVal >= 0 && eVal <= 0);
                    if (!in) continue;
                    int d2 = dx * dx + dy2;
                    if (d2 > ro2 || d2 < ri2) continue;
                    if (d2 <= ro_in2 && d2 >= ri_out2) { row[px] = swFg; continue; }
                    int a = 255;
                    if (d2 > ro_in2) { int aO = (ro2 - d2) * 255 / roSpan; if (aO < a) a = aO; }
                    if (d2 < ri_out2) { int aI = (d2 - ri2) * 255 / riSpan; if (aI < a) a = aI; }
                    if (a > 3) blendAbs(px, py, fg16, (uint8_t)a);
                }
            }
        };

        for (int py = y0; py <= y1; py++) {
            int dy = 2 * (py - acy) + 1;
            int dy2 = dy * dy;
            if (dy2 > ro2) continue;
            int maxDx = isqrt32(ro2 - dy2);
            int rx0 = std::max(x0, acx - (maxDx >> 1) - 1);
            int rx1 = std::min(x1, acx + (maxDx >> 1) + 1);
            if (rx0 > rx1) continue;
            uint16_t* row = buf + py * bw;
            if (dy2 < ri2) {
                int h = isqrt32(ri2 - dy2);
                int holeL = acx - (h >> 1) + 1;
                int holeR = acx + (h >> 1) - 2;
                if (holeL <= holeR) {
                    int l1 = std::min(rx1, holeL - 1);
                    if (rx0 <= l1) drawSpan(py, row, dy, dy2, rx0, l1);
                    int r0 = std::max(rx0, holeR + 1);
                    if (r0 <= rx1) drawSpan(py, row, dy, dy2, r0, rx1);
                    continue;
                }
            }
            drawSpan(py, row, dy, dy2, rx0, rx1);
        }
    }

    /* ---- Text rendering matching TFT_eSPI font IDs 1, 2, 4, 6, 7 ---- */
    void setTextFont(uint8_t f) { font = f; }
    void setTextDatum(uint8_t d) { datum = d; }
    void setTextColor(uint16_t c) { fgColor = c; }

    static int fontHeight(uint8_t f) {
        switch (f) {
            case 1: return 8;
            case 2: return 14;
            case 4: return 22;
            case 6: return 36;
            case 7: return 42;
            default: return 8;
        }
    }
    static int charAdvance(char ch, uint8_t f) {
        if (f == 1) return 6;
        if (f == 2) return (ch == ' ' || ch == ':' || ch == '.') ? 5 : 8;
        if (f == 4) return (ch == ':') ? 7 : (ch == ' ') ? 6 : 12;
        if (f == 6) return (ch == ':') ? 10 : (ch == ' ') ? 8 : 22;
        if (f == 7) return (ch == ':') ? 11 : (ch == ' ') ? 10 : 25;
        return 6;
    }
    int16_t textWidth(const char* s, int f = -1) const {
        uint8_t ff = (f < 0) ? font : (uint8_t)f;
        int w = 0;
        for (const char* p = s; p && *p; p++) w += charAdvance(*p, ff);
        return (int16_t)w;
    }

    void drawSegGlyph(int x, int y, int gw, int gh, int th, char ch, uint16_t c, bool rounded) {
        static const uint8_t M[10] = {0x3F,0x06,0x5B,0x4F,0x66,0x6D,0x7D,0x07,0x7F,0x6F};
        if (ch == ':') {
            int cx = x + gw / 2;
            fillSmoothCircle((float)cx, (float)(y + gh / 3), (float)(th * 0.65f), c);
            fillSmoothCircle((float)cx, (float)(y + (gh * 2) / 3), (float)(th * 0.65f), c);
            return;
        }
        uint8_t m = 0;
        if (ch >= '0' && ch <= '9') m = M[ch - '0'];
        else if (ch == '-') m = 0x40;
        else return;
        int mid = y + (gh - th) / 2;
        int vh = (gh - 3 * th) / 2;
        int r = rounded ? th / 2 : 1;
        auto seg = [&](int sx, int sy, int sw, int sh) {
            if (rounded) fillSmoothRoundRect((float)sx, (float)sy, (float)sw, (float)sh, (float)r, c);
            else fillRect(sx, sy, sw, sh, c);
        };
        if (m & 0x01) seg(x + th, y, gw - 2 * th, th);
        if (m & 0x02) seg(x + gw - th, y + th, th, vh);
        if (m & 0x04) seg(x + gw - th, mid + th, th, vh);
        if (m & 0x08) seg(x + th, y + gh - th, gw - 2 * th, th);
        if (m & 0x10) seg(x, mid + th, th, vh);
        if (m & 0x20) seg(x, y + th, th, vh);
        if (m & 0x40) seg(x + th, mid, gw - 2 * th, th);
    }

    void drawBitmapGlyph(int x, int y, int sx, int sy, char ch, uint16_t c, bool bold) {
        unsigned char uc = (unsigned char)ch;
        if (uc < 32 || uc > 126) uc = ' ';
        const uint8_t* col = WUP_FONT5X7[uc - 32];
        for (int i = 0; i < 5; i++) {
            uint8_t bits = col[i];
            for (int j = 0; j < 7; j++) {
                if (bits & (1 << j)) {
                    fillRect(x + i * sx, y + j * sy, sx + (bold ? 1 : 0), sy, c);
                }
            }
        }
    }

    int16_t drawString(const char* s, int x, int y) {
        if (!s || !*s) return 0;
        int tw = textWidth(s, font);
        int th = fontHeight(font);
        int dx = x, dy = y;
        if (datum == TC_DATUM || datum == MC_DATUM || datum == BC_DATUM) dx -= tw / 2;
        else if (datum == TR_DATUM || datum == MR_DATUM || datum == BR_DATUM) dx -= tw;
        if (datum == ML_DATUM || datum == MC_DATUM || datum == MR_DATUM) dy -= th / 2;
        else if (datum == BL_DATUM || datum == BC_DATUM || datum == BR_DATUM) dy -= th;

        int cx = dx;
        for (const char* p = s; *p; p++) {
            char ch = *p;
            int adv = charAdvance(ch, font);
            if (font == 1) {
                drawBitmapGlyph(cx, dy, 1, 1, ch, fgColor, false);
            } else if (font == 2) {
                if (ch == ' ') { cx += adv; continue; }
                drawBitmapGlyph(cx, dy + 1, 1, 2, ch, fgColor, true);
            } else if (font == 4) {
                if ((ch >= '0' && ch <= '9') || ch == ':' || ch == '-') {
                    int gw = (ch == ':') ? 6 : 10;
                    drawSegGlyph(cx + 1, dy + 1, gw, 20, 3, ch, fgColor, true);
                } else if (ch != ' ') {
                    drawBitmapGlyph(cx + 1, dy + 2, 2, 2, ch, fgColor, false);
                }
            } else if (font == 6) {
                int gw = (ch == ':') ? 8 : 19;
                drawSegGlyph(cx + 1, dy + 1, gw, 34, 4, ch, fgColor, true);
            } else if (font == 7) {
                int gw = (ch == ':') ? 9 : 22;
                drawSegGlyph(cx + 1, dy + 1, gw, 40, 5, ch, fgColor, false);
            }
            cx += adv;
        }
        return (int16_t)tw;
    }
};
