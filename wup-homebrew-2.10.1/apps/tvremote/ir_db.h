/* ir_db.h — Base IR complete (29 appareils EU/Monde + Box + Audio) & 9 protocoles materiels */
#pragma once
#include <stdint.h>
#include "wup.h"

enum {
    /* 0..14 : touches principales */
    K_POWER, K_INPUT, K_MUTE, K_MENU,
    K_UP, K_DOWN, K_LEFT, K_RIGHT, K_OK, K_BACK, K_HOME,
    K_VOLU, K_VOLD, K_CHU, K_CHD,
    /* 15..26 : pave numerique 123 */
    K_0, K_1, K_2, K_3, K_4, K_5, K_6, K_7, K_8, K_9, K_DASH, K_ENTER,
    /* 27..29 : infos TV Europe */
    K_GUIDE, K_INFO, K_SUB,
    /* 30..33 : 4 touches couleur */
    K_RED, K_GREEN, K_YELLOW, K_BLUE,
    /* 34..41 : multimedia complet */
    K_PLAY, K_PAUSE, K_STOP, K_REW, K_FWD, K_PREV, K_NEXT, K_ASPECT,
    NKEYS
};

static const char *const KEY_NAMES[NKEYS] = {
    "Power", "Source", "Muet", "Menu",
    "Haut", "Bas", "Gauche", "Droite", "OK", "Retour", "Accueil",
    "Vol +", "Vol -", "Ch +", "Ch -",
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "-", "Valider",
    "Guide", "Info", "Sous-titres",
    "Rouge", "Vert", "Jaune", "Bleu",
    "Play", "Pause", "Stop", "Rembob <<", "Avance >>", "Prec |<", "Suiv >|", "Format"
};

enum { CAT_TV = 0, CAT_BOX = 1, CAT_AUDIO = 2, CAT_COUNT = 3 };
enum { P_SAMSUNG, P_NEC, P_SONY12, P_RC5, P_PANASONIC, P_JVC, P_SHARP };

typedef struct {
    const char *name;
    uint8_t cat;
    uint8_t proto;
    uint16_t addr;
    short code[NKEYS];
} brand_t;

#define X -1
static const brand_t BRANDS[] = {
    /* ==================== TV EUROPE & MONDE (19) ==================== */
    { "Samsung TV", CAT_TV, P_SAMSUNG, 7, {
        /* Pwr  Src   Mut   Mnu   Up   Dn   Lt    Rt   OK   Bck  Hom  V+   V-   C+   C- */
           2,   1,    15,   26,   96,  97,  101,  98,  104, 88,  121, 7,   11,  18,  16,
        /* 0    1   2   3   4   5   6   7    8    9   -   Ent */
           17,  4,  5,  6,  8,  9,  10, 12,  13,  14, X,  104,
        /* Gde  Inf  Sub   Red  Grn  Yel  Blu */
           79,  31,  37,   108, 20,  21,  22,
        /* Ply  Pau  Stp  Rew  Fwd  Prv  Nxt  Asp */
           71,  74,  70,  69,  72,  73,  75,  62
    }},
    { "LG TV", CAT_TV, P_NEC, 4, {
           8,   11,   9,    67,   64,  65,  7,    6,   68,  40,  124, 2,   3,   0,   1,
           16,  17, 18, 19, 20, 21, 22, 23,  24,  25, 76, 68,
           171, 170, 57,   114, 113, 99,  97,
           176, 186, 177, 143, 142, 178, 179, 121
    }},
    { "Sony TV", CAT_TV, P_SONY12, 1, {
           21,  37,   20,   96,   116, 117, 52,   51,  101, 99,  96,  18,  19,  16,  17,
           9,   0,  1,  2,  3,  4,  5,  6,   7,   8,  X,  11,
           109, 58,  23,   37,  38,  39,  40,
           26,  25,  24,  27,  28,  56,  57,  61
    }},
    { "Philips TV", CAT_TV, P_RC5, 0, {
           12,  56,   13,   84,   80,  81,  85,   86,  87,  10,  84,  16,  17,  32,  33,
           0,   1,  2,  3,  4,  5,  6,  7,   8,   9,  X,  87,
           15,  15,  60,   107, 108, 109, 110,
           53,  48,  54,  50,  52,  33,  32,  126
    }},
    { "Panasonic TV", CAT_TV, P_PANASONIC, 128, {
           0x3d,0x05, 0x32, 0x52, 0x4a,0x4b,0x4e, 0x4f,0x49,0xd4,0x8c,0x20,0x21,0x34,0x35,
           0x19,0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18, X, 0x49,
           0x87,0x39,0x91, 0x70,0x71,0x72,0x73,
           0x50,0x51,0x52,0x53,0x54,0x55,0x56,0xde
    }},
    { "Hisense TV", CAT_TV, P_NEC, 4, {
           8,   0x0b, 9,    0x43, 0x56,0x57,0x58, 0x59,0x5a,0x04,0x4a,2,   3,   0,   1,
           0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19, X, 0x5a,
           0x4b,0x0c,0x52, 0x53,0x54,0x55,0x51,
           0x44,0x45,0x46,0x47,0x48,0x49,0x4c,0x0e
    }},
    { "Thomson / TCL EU", CAT_TV, P_NEC, 0x04, {
           0x08,0x0b, 0x09, 0x43, 0x40,0x41,0x07, 0x06,0x44,0x28,0x7c,0x02,0x03,0x00,0x01,
           0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19, X, 0x44,
           0xab,0xaa,0x39, 0x72,0x71,0x63,0x61,
           0xb0,0xba,0xb1,0x8f,0x8e,0xb2,0xb3,0x79
    }},
    { "TCL / Roku TV", CAT_TV, P_NEC, 0xc7ea, {
           0x97,X,    0x20, X,    0x19,0x33,0x1e, 0x2d,0x2a,0x66,0x03,0x0f,0x10,X,   X,
           X,   X,  X,  X,  X,  X,  X,  X,   X,   X,  X,  0x2a,
           X,   0x61,X,    X,   X,   X,   X,
           0x4c,0x4c,X,   0x55,0xaa,X,   X,   X
    }},
    { "Brandt / Vestel TV", CAT_TV, P_RC5, 0, {
           12,  56,   13,   48,   32,  33,  17,   16,  53,  10,  48,  16,  17,  32,  33,
           0,   1,  2,  3,  4,  5,  6,  7,   8,   9,  X,  53,
           47,  18,  31,   55,  54,  50,  52,
           53,  48,  54,  50,  52,  33,  32,  43
    }},
    { "Sharp TV", CAT_TV, P_SHARP, 1, {
           0x16,0x13, 0x17, 0x4b, 0x57,0x20,0xd7, 0xd8,0x52,0xe4,0x4b,0x14,0x15,0x11,0x12,
           0x0a,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09, X, 0x52,
           0x48,0x1b,0x4f, 0x62,0x63,0x64,0x65,
           X,   X,   X,   X,   X,   X,   X,   0x4c
    }},
    { "Grundig TV", CAT_TV, P_NEC, 0x00, {
           0x0c,0x38, 0x0d, 0x30, 0x20,0x21,0x11, 0x10,0x35,0x0a,0x30,0x10,0x11,0x20,0x21,
           0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09, X, 0x35,
           0x2f,0x12,0x1f, 0x37,0x36,0x32,0x34,
           0x35,0x30,0x36,0x32,0x34,X,   X,   0x2b
    }},
    { "Toshiba TV", CAT_TV, P_NEC, 64, {
           18,  15,   16,   128,  25,  29,  66,   64,  33,  88,  128, 26,  30,  27,  31,
           0,   1,  2,  3,  4,  5,  6,  7,   8,   9,  X,  23,
           110, 18,  72,   114, 115, 116, 117,
           70,  71,  72,  73,  74,  75,  76,  84
    }},
    { "JVC TV", CAT_TV, P_JVC, 3, {
           0x17,0x13, 0x1c, 0x2e, 0x19,0x18,0x1e, 0x1f,0x2f,0x2d,0x2e,0x1e,0x1f,0x19,0x18,
           0x20,0x21,0x22,0x23,0x24,0x25,0x26,0x27,0x28,0x29, X, 0x2f,
           X,   0x14,X,    X,   X,   X,   X,
           X,   X,   X,   X,   X,   X,   X,   0x75
    }},
    { "Hitachi TV", CAT_TV, P_NEC, 0x0a, {
           0x17,0x32, 0x18, 0x55, 0x19,0x1a,0x1b, 0x1c,0x1d,0x56,0x55,0x12,0x15,0x11,0x14,
           0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09, X, 0x1d,
           0x58,0x1f,0x59, 0x60,0x61,0x62,0x63,
           X,   X,   X,   X,   X,   X,   X,   0x5a
    }},
    { "Blaupunkt TV", CAT_TV, P_NEC, 0x00, {
           0x40,0x48, 0x41, 0x46, 0x0b,0x0e,0x10, 0x11,0x0d,0x42,0x46,0x1a,0x1e,0x1b,0x1f,
           0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09, X, 0x0d,
           0x4a,0x44,0x4c, 0x50,0x51,0x52,0x53,
           0x54,0x55,0x56,0x57,0x58,X,   X,   0x4e
    }},
    { "Haier TV", CAT_TV, P_NEC, 0x08, {
           0x0b,0x0a, 0x0c, 0x15, 0x16,0x17,0x18, 0x19,0x1a,0x1b,0x15,0x11,0x12,0x13,0x14,
           0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09, X, 0x1a,
           0x1c,0x1d,0x1e, 0x20,0x21,0x22,0x23,
           0x24,0x25,0x26,0x27,0x28,X,   X,   0x1f
    }},
    { "Xiaomi / Mi TV", CAT_TV, P_NEC, 0x80, {
           0x12,0x16, 0x13, 0x1a, 0x02,0x03,0x04, 0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,0x0c,
           X,   X,  X,  X,  X,  X,  X,  X,   X,   X,  X,  0x06,
           X,   0x1b,X,    X,   X,   X,   X,
           0x06,0x06,X,   0x04,0x05,X,   X,   X
    }},
    { "Vizio TV", CAT_TV, P_NEC, 4, {
           8,   0x2f, 9,    0x4f, 0x45,0x46,0x47, 0x48,0x44,0x4a,0x2d,2,   3,   0,   1,
           0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19, X, 0x44,
           0x4b,0x0c,0x52, 0x53,0x54,0x55,0x51,
           0x30,0x31,0x32,0x33,0x34,X,   X,   0x77
    }},
    { "Insignia TV", CAT_TV, P_NEC, 0x0586, {
           15,  29,   14,   20,   66,  67,  22,   21,  24,  27,  20,  12,  13,  10,  11,
           9,   0,  1,  2,  3,  4,  5,  6,   7,   8,  X,  24,
           25,  26,  28,   X,   X,   X,   X,
           X,   X,   X,   X,   X,   X,   X,   30
    }},

    /* ==================== BOX TV & LECTEURS (5) ==================== */
    { "Freebox IR", CAT_BOX, P_NEC, 0x00, {
           0x12,0x1c, 0x13, 0x10, 0x01,0x02,0x03, 0x04,0x05,0x06,0x10,0x14,0x15,0x16,0x17,
           0x20,0x21,0x22,0x23,0x24,0x25,0x26,0x27,0x28,0x29, X, 0x05,
           0x18,0x19,0x1a, 0x30,0x31,0x32,0x33,
           0x34,0x35,0x36,0x37,0x38,0x39,0x3a,X
    }},
    { "Orange TV (IR)", CAT_BOX, P_RC5, 0, {
           12,  56,   13,   48,   80,  81,  85,   86,  87,  10,  48,  16,  17,  32,  33,
           0,   1,  2,  3,  4,  5,  6,  7,   8,   9,  X,  87,
           47,  15,  60,   107, 108, 109, 110,
           53,  48,  54,  50,  52,  33,  32,  X
    }},
    { "Apple TV IR", CAT_BOX, P_NEC, 0x87ee, {
           X,   X,    X,    0x02, 0x0b,0x0d,0x08, 0x07,0x04,0x02,0x02,X,   X,   X,   X,
           X,   X,  X,  X,  X,  X,  X,  X,   X,   X,  X,  0x04,
           X,   X,   X,    X,   X,   X,   X,
           0x5f,0x5f,X,   0x08,0x07,0x08,0x07,X
    }},
    { "Android / Mi Box", CAT_BOX, P_NEC, 0x80, {
           0x12,X,    0x13, 0x1a, 0x02,0x03,0x04, 0x05,0x06,0x07,0x08,0x09,0x0a,X,   X,
           X,   X,  X,  X,  X,  X,  X,  X,   X,   X,  X,  0x06,
           X,   X,   X,    X,   X,   X,   X,
           0x06,0x06,X,   0x04,0x05,X,   X,   X
    }},
    { "Lecteur DVD/BD (Sony)", CAT_BOX, P_SONY12, 26, {
           21,  22,   X,    27,   57,  58,  59,   60,  61,  62,  27,  X,   X,   X,   X,
           9,   0,  1,  2,  3,  4,  5,  6,   7,   8,  X,  61,
           X,   28,  29,   X,   X,   X,   X,
           50,  57,  56,  51,  52,  48,  49,  X
    }},

    /* ==================== AUDIO & BARRES DE SON (5) ==================== */
    { "Samsung Soundbar", CAT_AUDIO, P_SAMSUNG, 0x30, {
           0x02,0x01, 0x0f, 0x1a, 0x60,0x61,0x65, 0x62,0x68,0x58,X,   0x07,0x0b,X,   X,
           X,   X,  X,  X,  X,  X,  X,  X,   X,   X,  X,  X,
           X,   X,   X,    X,   X,   X,   X,
           0x47,0x4a,0x46,0x45,0x48,0x49,0x4b,X
    }},
    { "LG Soundbar", CAT_AUDIO, P_NEC, 0x2c2c, {
           0x40,0x48, 0x41, 0x46, 0x0b,0x0e,0x10, 0x11,0x0d,X,   X,   0x02,0x03,X,   X,
           X,   X,  X,  X,  X,  X,  X,  X,   X,   X,  X,  X,
           X,   X,   X,    X,   X,   X,   X,
           0xb0,0xba,0xb1,0x8f,0x8e,0xb2,0xb3,X
    }},
    { "Yamaha Audio", CAT_AUDIO, P_NEC, 0x7a, {
           0x1f,0x14, 0x1c, 0x9c, 0x9d,0x9e,0x9f, 0xa0,0xde,0xaa,X,   0x1a,0x1b,X,   X,
           X,   X,  X,  X,  X,  X,  X,  X,   X,   X,  X,  X,
           X,   0x55,X,    X,   X,   X,   X,
           0x08,0x09,0x0a,0x0c,0x0d,0x0b,0x0e,X
    }},
    { "Denon / Marantz", CAT_AUDIO, P_SHARP, 2, {
           0x01,0x04, 0x05, 0x2b, 0x2c,0x2d,0x2e, 0x2f,0x30,0x31,X,   0x02,0x03,X,   X,
           X,   X,  X,  X,  X,  X,  X,  X,   X,   X,  X,  X,
           X,   X,   X,    X,   X,   X,   X,
           0x32,0x33,0x34,X,   X,   X,   X,   X
    }},
    { "Bose / JBL Audio", CAT_AUDIO, P_NEC, 0x5d, {
           0x4c,0x0f, 0x01, 0x06, 0x18,0x19,0x1a, 0x1b,0x1c,0x1d,X,   0x03,0x02,X,   X,
           X,   X,  X,  X,  X,  X,  X,  X,   X,   X,  X,  X,
           X,   X,   X,    X,   X,   X,   X,
           0x55,0x55,0x56,0x57,0x58,0x59,0x5a,X
    }},
};
#undef X

#define NBRANDS ((int)(sizeof BRANDS / sizeof BRANDS[0]))

/* ---- Encodeurs IR materiels supplementaires ---- */
static int ir_rc5_toggle;

static void ir_send_panasonic(uint8_t dev, uint8_t sub, uint8_t fn) {
    uint8_t bytes[6] = { 0x02, 0x20, dev, sub, fn, (uint8_t)(dev ^ sub ^ fn) };
    uint32_t us[2 + 48 * 2 + 1];
    int n = 0;
    us[n++] = 3456; us[n++] = 1728;
    for (int b = 0; b < 6; b++)
        for (int i = 0; i < 8; i++) { us[n++] = 432; us[n++] = (bytes[b] >> i & 1) ? 1296 : 432; }
    us[n++] = 432;
    wup_ir_send(36700, us, n);
}

static void ir_send_jvc(uint8_t addr, uint8_t cmd) {
    uint32_t us[2 + 16 * 2 + 1];
    int n = 0;
    us[n++] = 8400; us[n++] = 4200;
    uint16_t word = (uint16_t)(addr | ((uint16_t)cmd << 8));
    for (int i = 0; i < 16; i++) { us[n++] = 526; us[n++] = (word >> i & 1) ? 1574 : 526; }
    us[n++] = 526;
    wup_ir_send(38000, us, n);
}

static void ir_send_sharp(uint8_t addr, uint8_t cmd) {
    /* Sharp 15-bit: 5-bit addr + 8-bit cmd + 2-bit exp/chk, followed by inverted frame */
    uint32_t us[15 * 2 + 2 + 15 * 2 + 1];
    int n = 0;
    uint16_t f1 = (uint16_t)((addr & 0x1f) | ((cmd & 0xff) << 5) | (1u << 13));
    uint16_t f2 = (uint16_t)((addr & 0x1f) | (((~cmd) & 0xff) << 5) | (2u << 13));
    for (int i = 0; i < 15; i++) { us[n++] = 320; us[n++] = (f1 >> i & 1) ? 1680 : 680; }
    us[n++] = 320; us[n++] = 40000;
    for (int i = 0; i < 15; i++) { us[n++] = 320; us[n++] = (f2 >> i & 1) ? 1680 : 680; }
    us[n++] = 320;
    wup_ir_send(38000, us, n);
}

static void ir_send_brand_key(int brand_idx, int key_idx) {
    if (brand_idx < 0 || brand_idx >= NBRANDS || key_idx < 0 || key_idx >= NKEYS) return;
    const brand_t *b = &BRANDS[brand_idx];
    int c = b->code[key_idx];
    if (c < 0) return;
    switch (b->proto) {
    case P_SAMSUNG:   wup_ir_send_samsung((uint8_t)b->addr, (uint8_t)c); break;
    case P_NEC:       wup_ir_send_nec(b->addr, (uint8_t)c); break;
    case P_SONY12:    wup_ir_send_sony(12, b->addr, (uint8_t)c, 0); break;
    case P_RC5:       ir_rc5_toggle = !ir_rc5_toggle; wup_ir_send_rc5((uint8_t)b->addr, (uint8_t)c, ir_rc5_toggle); break;
    case P_PANASONIC: ir_send_panasonic((uint8_t)b->addr, 0, (uint8_t)c); break;
    case P_JVC:       ir_send_jvc((uint8_t)b->addr, (uint8_t)c); break;
    case P_SHARP:     ir_send_sharp((uint8_t)b->addr, (uint8_t)c); break;
    }
}
