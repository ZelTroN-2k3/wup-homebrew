/* tv_ir.h — Module infrarouge compact pour le controle combo TV (Power, Source, Vol+, Vol-, Muet)
 * depuis TV Remote Free (Wii U GamePad). */
#pragma once
#include <stdint.h>
#include "wup.h"

enum {
    TIR_POWER = 0,
    TIR_INPUT,
    TIR_VOLU,
    TIR_VOLD,
    TIR_MUTE,
    TIR_NKEYS
};

enum {
    TP_NONE = 0,
    TP_SAMSUNG,
    TP_NEC,
    TP_SONY,
    TP_RC5,
    TP_PANA,
    TP_SHARP
};

typedef struct {
    const char *name;
    uint8_t proto;
    uint32_t addr;
    int16_t code[TIR_NKEYS];
} tv_ir_brand_t;

static const tv_ir_brand_t TV_IR_BRANDS[] = {
    { "Aucune (Desactive)", TP_NONE,    0x0000,   { -1, -1, -1, -1, -1 } },
    { "Samsung TV",         TP_SAMSUNG, 0x07,     { 0x02, 0x01, 0x07, 0x0B, 0x0F } },
    { "LG TV",              TP_NEC,     0x04,     { 0x08, 0x0B, 0x02, 0x03, 0x09 } },
    { "Sony TV",            TP_SONY,    0x01,     { 0x15, 0x25, 0x12, 0x13, 0x14 } },
    { "Philips TV",         TP_RC5,     0x00,     { 0x0C, 0x38, 0x10, 0x11, 0x0D } },
    { "Panasonic TV",       TP_PANA,    0x400401, { 0x3D, 0x05, 0x20, 0x21, 0x32 } },
    { "Hisense TV",         TP_NEC,     0xBF00,   { 0x0D, 0x12, 0x44, 0x43, 0x0E } },
    { "Thomson / TCL TV",   TP_NEC,     0xBF00,   { 0x0D, 0x12, 0x44, 0x43, 0x0E } },
    { "Sharp TV",           TP_SHARP,   0x01,     { 0x16, 0x13, 0x14, 0x15, 0x17 } },
    { "Toshiba TV",         TP_NEC,     0x40,     { 0x12, 0x0F, 0x1A, 0x1E, 0x10 } },
};
#define N_TV_IR ((int)(sizeof TV_IR_BRANDS / sizeof TV_IR_BRANDS[0]))

static uint8_t tvir_rc5_tog = 0;

static void tv_ir_send(int brand_idx, int key) {
    if (brand_idx <= 0 || brand_idx >= N_TV_IR || key < 0 || key >= TIR_NKEYS) return;
    const tv_ir_brand_t *b = &TV_IR_BRANDS[brand_idx];
    int c = b->code[key];
    if (c < 0) return;
    uint32_t d[128];
    int n = 0;

    if (b->proto == TP_SAMSUNG) {
        d[n++] = 4500; d[n++] = 4500;
        uint32_t w = (b->addr & 0xFF) | ((b->addr & 0xFF) << 8) | ((uint32_t)c << 16) | (((uint32_t)(~c & 0xFF)) << 24);
        for (int i = 0; i < 32; i++) { d[n++] = 560; d[n++] = ((w >> i) & 1) ? 1690 : 560; }
        d[n++] = 560;
        wup_ir_send(38000, d, n);
    } else if (b->proto == TP_NEC) {
        d[n++] = 9000; d[n++] = 4500;
        uint32_t lo = (b->addr > 0xFF) ? (b->addr & 0xFFFF) : ((b->addr & 0xFF) | (((~b->addr) & 0xFF) << 8));
        uint32_t w = lo | ((uint32_t)c << 16) | (((uint32_t)(~c & 0xFF)) << 24);
        for (int i = 0; i < 32; i++) { d[n++] = 560; d[n++] = ((w >> i) & 1) ? 1690 : 560; }
        d[n++] = 560;
        wup_ir_send(38000, d, n);
    } else if (b->proto == TP_SONY) {
        uint32_t w = ((uint32_t)c & 0x7F) | ((b->addr & 0x1F) << 7);
        for (int r = 0; r < 3; r++) {
            uint32_t t = 0;
            d[n++] = 2400; t += 2400;
            for (int i = 0; i < 12; i++) {
                d[n++] = 600; t += 600;
                uint32_t m = ((w >> i) & 1) ? 1200 : 600;
                d[n++] = m; t += m;
            }
            if (r < 2) d[n++] = (t < 45000) ? (45000 - t) : 10000;
        }
        wup_ir_send(40000, d, n);
    } else if (b->proto == TP_RC5) {
        tvir_rc5_tog ^= 1;
        uint32_t w = (1u << 13) | (1u << 12) | ((uint32_t)tvir_rc5_tog << 11) | ((b->addr & 0x1F) << 6) | ((uint32_t)c & 0x3F);
        int mark = 0;
        for (int i = 13; i >= 0; i--) {
            int bit = (w >> i) & 1;
            int a = bit ? 0 : 1, bb = bit ? 1 : 0;
            int half[2] = { a, bb };
            for (int h = 0; h < 2; h++) {
                if (n == 0) { if (half[h]) { d[n++] = 889; mark = 1; } }
                else if (half[h] == mark) d[n - 1] += 889;
                else { d[n++] = 889; mark = half[h]; }
            }
        }
        if ((n & 1) == 0 && n > 0) n--;
        wup_ir_send(36000, d, n);
    } else if (b->proto == TP_PANA) {
        uint8_t bytes[6] = { 0x02, 0x20, 0x80, 0x00, (uint8_t)(c & 0xFF), 0 };
        bytes[5] = (uint8_t)(bytes[2] ^ bytes[3] ^ bytes[4]);
        d[n++] = 3500; d[n++] = 1750;
        for (int by = 0; by < 6; by++) {
            for (int i = 0; i < 8; i++) {
                d[n++] = 432;
                d[n++] = ((bytes[by] >> i) & 1) ? 1296 : 432;
            }
        }
        d[n++] = 432;
        wup_ir_send(36700, d, n);
    } else if (b->proto == TP_SHARP) {
        uint32_t base = (b->addr & 0x1F) | (((uint32_t)c & 0xFF) << 5) | (1u << 13);
        for (int pass = 0; pass < 2; pass++) {
            uint32_t w = pass ? (base ^ 0x7FE0u) : base;
            for (int i = 0; i < 15; i++) {
                d[n++] = 320;
                d[n++] = ((w >> i) & 1) ? 1680 : 680;
            }
            d[n++] = 320;
            if (pass == 0) d[n++] = 40000;
        }
        wup_ir_send(38000, d, n);
    }
}
