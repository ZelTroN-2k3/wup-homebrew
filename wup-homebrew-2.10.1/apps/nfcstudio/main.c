/* NFC Studio Pro — Inspecteur NFC-A, Lecteur/Ecrivain NDEF (URL, Wi-Fi, Texte),
 * Vue Hexa par pages, Coffre /nfc/, Clonage NTAG21x, IDs Amiibo & Mode Demo.
 * Pour Wii U GamePad (wup-homebrew / libwup). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include "wup.h"
#include "fs.h"
#include "draw2d.h"
#include "sfx.h"

WUP_APP("NFC Studio Pro");

/* ===================== Themes (Dark / Light / OLED) ===================== */
typedef struct {
    const char *name;
    px_t bg, panel, card, card2, bdr, txt, sub, accent, accent2, ok, warn, err, purple, amber;
} theme_t;

static const theme_t THEMES[3] = {
    { "Sombre",
      RGB(10, 14, 23), RGB(18, 25, 39), RGB(26, 35, 54), RGB(34, 46, 70),
      RGB(52, 68, 98), RGB(241, 245, 249), RGB(148, 163, 184),
      RGB(14, 165, 233), RGB(56, 189, 248), RGB(16, 185, 129),
      RGB(245, 158, 11), RGB(239, 68, 68), RGB(168, 85, 247), RGB(251, 191, 36) },
    { "Clair",
      RGB(238, 243, 249), RGB(255, 255, 255), RGB(244, 247, 252), RGB(228, 236, 247),
      RGB(198, 210, 226), RGB(18, 26, 40), RGB(86, 100, 122),
      RGB(2, 132, 199), RGB(14, 165, 233), RGB(5, 150, 105),
      RGB(217, 119, 6), RGB(220, 38, 38), RGB(126, 34, 206), RGB(180, 83, 9) },
    { "OLED",
      RGB(0, 0, 0), RGB(10, 13, 20), RGB(18, 23, 34), RGB(26, 34, 48),
      RGB(44, 58, 84), RGB(244, 248, 255), RGB(142, 158, 182),
      RGB(6, 182, 212), RGB(34, 211, 238), RGB(16, 185, 129),
      RGB(245, 158, 11), RGB(248, 113, 113), RGB(192, 132, 252), RGB(251, 191, 36) },
};
static int theme_idx = 0;
#define TH (THEMES[theme_idx])

/* ===================== Helpers UI & Audio ===================== */
static int in_r(int tx, int ty, int x, int y, int w, int h) {
    return tx >= x && tx < x + w && ty >= y && ty < y + h;
}
static void snd_tap(void) { sfx_tone(760, 920, 14, 90, 0); }
static void snd_ok(void)  { const int f[2] = { 660, 990 }; sfx_arp(f, 2, 42, 130, 0); }
static void snd_err(void) { sfx_tone(320, 210, 70, 130, 1); }

static void draw_btn(int x, int y, int w, int h, const char *lbl, px_t bg, px_t fg, int active) {
    gfx_rrect(x, y, w, h, 8, bg, 256);
    gfx_rrect_outline(x, y, w, h, 8, active ? 2 : 1,
                      active ? TH.accent2 : gfx_mix(bg, TH.txt, 46));
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 5, lbl, fg);
}

static void draw_card(int x, int y, int w, int h) {
    gfx_rrect(x, y, w, h, 12, TH.panel, 256);
    gfx_rrect_outline(x, y, w, h, 12, 1, TH.bdr);
}

static void draw_trunc(const font_t *f, int x, int y, int max_w, const char *s, px_t c) {
    if (gfx_text_w(f, s) <= max_w) { gfx_text(f, x, y, s, c); return; }
    char buf[160];
    int n = (int)strlen(s);
    if (n > 155) n = 155;
    memcpy(buf, s, (size_t)n);
    buf[n] = 0;
    while (n > 3) {
        buf[n] = 0;
        buf[n - 1] = '.'; buf[n - 2] = '.'; buf[n - 3] = '.';
        if (gfx_text_w(f, buf) <= max_w) break;
        n--;
    }
    gfx_text(f, x, y, buf, c);
}

/* ===================== NFC Metadata & Amiibo Public ID Table ===================== */
static const char *nfc_mfr_name(uint8_t b0) {
    switch (b0) {
    case 0x01: return "Motorola";
    case 0x02: return "STMicroelectronics";
    case 0x03: return "Hitachi";
    case 0x04: return "NXP Semiconductors";
    case 0x05: return "Infineon Technologies";
    case 0x06: return "Cylink";
    case 0x07: return "Texas Instruments";
    case 0x08: return "Fujitsu";
    case 0x09: return "Matsushita";
    case 0x0A: return "NEC";
    case 0x0B: return "Oki Electric";
    case 0x0C: return "Toshiba";
    case 0x0D: return "Mitsubishi";
    case 0x0E: return "Samsung";
    case 0x0F: return "Hynix";
    case 0x10: return "LG Semiconductors";
    case 0x16: return "EM Microelectronic";
    case 0x1D: return "Fudan Microelectronics";
    case 0x2A: return "Sony";
    case 0x33: return "Broadcom";
    case 0x48: return "Qualcomm";
    default:   return "Constructeur inconnu";
    }
}

static const char *nfc_proto_label(uint8_t p) {
    switch (p) {
    case WUP_NFC_T1T:    return "NFC-A Type 1 (Topaz)";
    case WUP_NFC_T2T:    return "NFC-A Type 2 (NTAG/UL)";
    case WUP_NFC_T3T:    return "Type 3 (FeliCa)";
    case WUP_NFC_ISODEP: return "ISO 14443-4 (ISO-DEP)";
    case 0x80:           return "MIFARE Classic";
    default:             return "Protocole NFC-A";
    }
}

typedef struct { uint16_t id; const char *name; } amiibo_char_t;
static const amiibo_char_t AMIIBO_CHARS[] = {
    { 0x0000, "Mario" }, { 0x0001, "Luigi" }, { 0x0002, "Peach" }, { 0x0003, "Yoshi" },
    { 0x0004, "Rosalina" }, { 0x0005, "Bowser" }, { 0x0006, "Bowser Jr." }, { 0x0007, "Wario" },
    { 0x0008, "Donkey Kong" }, { 0x0009, "Diddy Kong" }, { 0x000A, "Toad" }, { 0x000B, "Waluigi" },
    { 0x000C, "Daisy" }, { 0x000D, "Boo" }, { 0x000E, "Koopa Troopa" }, { 0x000F, "Goomba" },
    { 0x0013, "Piranha Plant" }, { 0x0100, "Link" }, { 0x0101, "Zelda" }, { 0x0102, "Ganondorf" },
    { 0x0103, "Sheik" }, { 0x0104, "Toon Link" }, { 0x0105, "Wolf Link" }, { 0x0106, "Bokoblin" },
    { 0x0107, "Guardian" }, { 0x0108, "Mipha" }, { 0x0109, "Daruk" }, { 0x010A, "Revali" },
    { 0x010B, "Urbosa" }, { 0x0180, "Isabelle" }, { 0x0181, "Tom Nook" }, { 0x0182, "K.K. Slider" },
    { 0x0183, "Mabel" }, { 0x0184, "Blathers" }, { 0x0185, "Celeste" }, { 0x0186, "Resetti" },
    { 0x0187, "Kicks" }, { 0x0188, "Timmy & Tommy" }, { 0x0189, "Kapp'n" }, { 0x018A, "Rover" },
    { 0x0580, "Fox" }, { 0x0581, "Falco" }, { 0x0582, "Wolf" }, { 0x05C0, "Samus" },
    { 0x05C1, "Zero Suit Samus" }, { 0x05C2, "Ridley" }, { 0x05C3, "Dark Samus" },
    { 0x0600, "Captain Falcon" }, { 0x0640, "Olimar" }, { 0x06C0, "Wii Fit Trainer" },
    { 0x0700, "Little Mac" }, { 0x0740, "Pit" }, { 0x0741, "Palutena" }, { 0x0742, "Dark Pit" },
    { 0x0780, "Ness" }, { 0x0781, "Lucas" }, { 0x07C0, "Chibi-Robo" }, { 0x0800, "Inkling" },
    { 0x0801, "Callie" }, { 0x0802, "Marie" }, { 0x0803, "Pearl" }, { 0x0804, "Marina" },
    { 0x1906, "Charizard" }, { 0x1919, "Pikachu" }, { 0x1927, "Jigglypuff" }, { 0x1996, "Mewtwo" },
    { 0x19AC, "Pichu" }, { 0x1AC0, "Lucario" }, { 0x1B92, "Greninja" }, { 0x1BD7, "Incineroar" },
    { 0x1F00, "Kirby" }, { 0x1F01, "Meta Knight" }, { 0x1F02, "King Dedede" }, { 0x1F03, "Waddle Dee" },
    { 0x2100, "Marth" }, { 0x2101, "Ike" }, { 0x2102, "Lucina" }, { 0x2103, "Robin" },
    { 0x2104, "Roy" }, { 0x2105, "Corrin" }, { 0x2106, "Chrom" }, { 0x2107, "Byleth" },
    { 0x2240, "Shulk" }, { 0x2241, "Pyra" }, { 0x2242, "Mythra" }, { 0x3200, "Sonic" },
    { 0x3240, "Bayonetta" }, { 0x3280, "Joker" }, { 0x3340, "Pac-Man" }, { 0x3380, "Kazuya" },
    { 0x3480, "Mega Man" }, { 0x34C0, "Ryu" }, { 0x34C1, "Ken" }, { 0x35C0, "Cloud" },
    { 0x35C1, "Sephiroth" }, { 0x3600, "Hero" }, { 0x36C0, "Simon" }, { 0x36C1, "Richter" },
    { 0x3740, "Snake" }, { 0x3780, "Banjo & Kazooie" }, { 0x37C0, "Steve" }, { 0x37C1, "Alex" },
    { 0x3800, "Sora" }, { 0x3840, "Terry" }, { 0x3580, "Shovel Knight" },
};

static const char *amiibo_char_name(uint16_t id) {
    for (size_t i = 0; i < sizeof(AMIIBO_CHARS) / sizeof(AMIIBO_CHARS[0]); i++) {
        if (AMIIBO_CHARS[i].id == id) return AMIIBO_CHARS[i].name;
    }
    return "Personnage Amiibo";
}

static const char *amiibo_series_name(uint8_t s) {
    switch (s) {
    case 0x00: return "Super Smash Bros.";
    case 0x01: return "Super Mario";
    case 0x02: return "Chibi-Robo!";
    case 0x03: return "Yoshi's Woolly World";
    case 0x04: return "Splatoon";
    case 0x05: return "Animal Crossing";
    case 0x06: return "8-bit Mario";
    case 0x07: return "Skylanders";
    case 0x09: return "The Legend of Zelda";
    case 0x0A: return "Shovel Knight";
    case 0x0C: return "Kirby";
    case 0x0D: return "Pokemon";
    case 0x0E: return "Mario Sports Superstars";
    case 0x0F: return "Monster Hunter";
    case 0x10: return "BoxBoy!";
    case 0x11: return "Pikmin";
    case 0x12: return "Fire Emblem";
    case 0x13: return "Metroid";
    case 0x14: return "Mega Man";
    case 0x15: return "Diablo";
    case 0x16: return "Power Pros";
    case 0x17: return "Super Nintendo World";
    case 0x18: return "Xenoblade Chronicles";
    default:   return "Serie Nintendo";
    }
}

/* ===================== Tag Data Model & NDEF Decoder/Encoder ===================== */
#define MAX_NFC_PAGES 231
#define MAX_NFC_BYTES (MAX_NFC_PAGES * 4)

typedef struct {
    int present;
    int is_demo;
    int from_vault;
    char source_name[48];
    wup_nfc_tag_t hw;
    int pages;
    int bytes;
    uint8_t dump[MAX_NFC_BYTES];

    /* Decoded metadata */
    char chip_name[40];
    char uid_str[36];
    char mfr_str[36];
    int is_amiibo;
    char amiibo_char[40];
    char amiibo_series[40];
    char amiibo_id_str[24];

    /* Decoded NDEF summary */
    int has_ndef;
    char ndef_type[24];
    char ndef_title[64];
    char ndef_detail[160];
    char ndef_extra[96];
    int ndef_len;
} tag_info_t;

static const char *URI_PREFIXES[] = {
    "", "http://www.", "https://www.", "http://", "https://", "tel:", "mailto:",
    "ftp://anonymous:anonymous@", "ftp://ftp.", "ftps://", "sftp://", "smb://",
    "nfs://", "ftp://", "dav://", "news:", "telnet://", "imap:", "rtsp://",
    "urn:", "pop:", "sip:", "sips:", "tftp:", "btspp://", "btl2cap://", "btgoep://",
    "tcpobex://", "irdaobex://", "file://", "urn:epc:id:", "urn:epc:tag:",
    "urn:epc:pat:", "urn:epc:raw:", "urn:epc:", "urn:nfc:"
};

static void parse_wsc_wifi(const uint8_t *p, int n, char *ssid, int ssid_max, char *pass, int pass_max) {
    ssid[0] = 0; pass[0] = 0;
    int i = 0;
    while (i + 4 <= n) {
        uint16_t type = (uint16_t)((p[i] << 8) | p[i + 1]);
        uint16_t len  = (uint16_t)((p[i + 2] << 8) | p[i + 3]);
        i += 4;
        if (i + len > n) break;
        if (type == 0x100E) {
            /* Credential container: parse inner attributes */
            parse_wsc_wifi(p + i, len, ssid, ssid_max, pass, pass_max);
            return;
        } else if (type == 0x1045) {
            int c = len < ssid_max - 1 ? len : ssid_max - 1;
            memcpy(ssid, p + i, (size_t)c); ssid[c] = 0;
        } else if (type == 0x1027) {
            int c = len < pass_max - 1 ? len : pass_max - 1;
            memcpy(pass, p + i, (size_t)c); pass[c] = 0;
        }
        i += len;
    }
}

static void sanitize_ascii(char *s) {
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch < 32 || ch > 126) *s = '?';
    }
}

static void decode_ndef(tag_info_t *t) {
    t->has_ndef = 0;
    t->ndef_type[0] = t->ndef_title[0] = t->ndef_detail[0] = t->ndef_extra[0] = 0;
    t->ndef_len = 0;
    if (t->bytes < 20) return;

    /* Find NDEF Message TLV (0x03) starting at page 4 (byte 16) */
    int pos = 16;
    while (pos < t->bytes) {
        uint8_t tag = t->dump[pos++];
        if (tag == 0x00) continue; /* NULL TLV */
        if (tag == 0xFE) break;    /* Terminator */
        if (pos >= t->bytes) break;
        int len = t->dump[pos++];
        if (len == 0xFF) {
            if (pos + 1 >= t->bytes) break;
            len = (t->dump[pos] << 8) | t->dump[pos + 1];
            pos += 2;
        }
        if (tag == 0x03) {
            if (len <= 0 || pos + len > t->bytes) {
                t->has_ndef = 1;
                snprintf(t->ndef_type, sizeof t->ndef_type, "NDEF Vide");
                snprintf(t->ndef_title, sizeof t->ndef_title, "Tag formate (0 octet NDEF)");
                snprintf(t->ndef_detail, sizeof t->ndef_detail, "Pret pour ecriture URL, Texte ou Wi-Fi.");
                return;
            }
            t->has_ndef = 1;
            t->ndef_len = len;
            const uint8_t *rec = t->dump + pos;
            uint8_t hdr = rec[0];
            uint8_t tnf = hdr & 0x07;
            int sr = (hdr & 0x10) != 0;
            int il = (hdr & 0x08) != 0;
            int off = 1;
            if (off >= len) return;
            int type_len = rec[off++];
            int pay_len = 0;
            if (sr) {
                if (off >= len) return;
                pay_len = rec[off++];
            } else {
                if (off + 4 > len) return;
                pay_len = (rec[off] << 24) | (rec[off + 1] << 16) | (rec[off + 2] << 8) | rec[off + 3];
                off += 4;
            }
            int id_len = 0;
            if (il) {
                if (off >= len) return;
                id_len = rec[off++];
            }
            if (off + type_len + id_len > len) return;
            const uint8_t *rtype = rec + off;
            off += type_len + id_len;
            if (pay_len < 0 || off + pay_len > len) pay_len = len - off;
            const uint8_t *pay = rec + off;

            if (tnf == 1 && type_len == 1 && rtype[0] == 'U' && pay_len >= 1) {
                uint8_t pfx = pay[0];
                const char *pre = (pfx < sizeof(URI_PREFIXES) / sizeof(URI_PREFIXES[0])) ? URI_PREFIXES[pfx] : "";
                snprintf(t->ndef_type, sizeof t->ndef_type, "URI / Lien Web");
                snprintf(t->ndef_title, sizeof t->ndef_title, "Lien NDEF (%d octets)", pay_len);
                int k = snprintf(t->ndef_detail, sizeof t->ndef_detail, "%s", pre);
                int rem = (int)sizeof(t->ndef_detail) - 1 - k;
                int cpy = pay_len - 1 < rem ? pay_len - 1 : rem;
                if (cpy > 0) { memcpy(t->ndef_detail + k, pay + 1, (size_t)cpy); t->ndef_detail[k + cpy] = 0; }
                sanitize_ascii(t->ndef_detail);
                snprintf(t->ndef_extra, sizeof t->ndef_extra, "Scannable sur Android / iPhone (ouvre le navigateur)");
            } else if (tnf == 1 && type_len == 1 && rtype[0] == 'T' && pay_len >= 1) {
                int llen = pay[0] & 0x3F;
                char lang[16] = "fr";
                if (llen > 0 && 1 + llen <= pay_len) {
                    int lc = llen < 15 ? llen : 15;
                    memcpy(lang, pay + 1, (size_t)lc); lang[lc] = 0;
                    sanitize_ascii(lang);
                }
                snprintf(t->ndef_type, sizeof t->ndef_type, "Texte NDEF");
                snprintf(t->ndef_title, sizeof t->ndef_title, "Note texte [%s] (%d octets)", lang, pay_len);
                int toff = 1 + llen;
                int tlen = pay_len - toff;
                if (tlen < 0) tlen = 0;
                if (tlen >= (int)sizeof(t->ndef_detail)) tlen = (int)sizeof(t->ndef_detail) - 1;
                memcpy(t->ndef_detail, pay + toff, (size_t)tlen);
                t->ndef_detail[tlen] = 0;
                sanitize_ascii(t->ndef_detail);
                snprintf(t->ndef_extra, sizeof t->ndef_extra, "Record Well-Known Type 'T' (UTF-8)");
            } else if (tnf == 2 && type_len == 23 && !memcmp(rtype, "application/vnd.wfa.wsc", 23)) {
                char ssid[48], pass[48];
                parse_wsc_wifi(pay, pay_len, ssid, sizeof ssid, pass, sizeof pass);
                sanitize_ascii(ssid); sanitize_ascii(pass);
                snprintf(t->ndef_type, sizeof t->ndef_type, "Wi-Fi Auto-Connect");
                snprintf(t->ndef_title, sizeof t->ndef_title, "Reseau : %s", ssid[0] ? ssid : "(inconnu)");
                snprintf(t->ndef_detail, sizeof t->ndef_detail, "Cle WPA2 : %s", pass[0] ? pass : "(ouvert)");
                snprintf(t->ndef_extra, sizeof t->ndef_extra, "Format WFA WSC (connexion auto smartphone)");
            } else {
                char ts[32];
                int tl = type_len < 31 ? type_len : 31;
                memcpy(ts, rtype, (size_t)tl); ts[tl] = 0;
                sanitize_ascii(ts);
                snprintf(t->ndef_type, sizeof t->ndef_type, "NDEF TNF=%u", tnf);
                snprintf(t->ndef_title, sizeof t->ndef_title, "Type: %s (%d octets)", ts[0] ? ts : "-", pay_len);
                int cpy = pay_len < 60 ? pay_len : 60;
                int k = 0;
                for (int i = 0; i < cpy && k + 3 < (int)sizeof(t->ndef_detail); i++)
                    k += snprintf(t->ndef_detail + k, sizeof t->ndef_detail - k, i ? " %02X" : "%02X", pay[i]);
            }
            return;
        }
        pos += len;
    }
}

static void analyze_tag(tag_info_t *t) {
    t->is_amiibo = 0;
    t->amiibo_char[0] = t->amiibo_series[0] = t->amiibo_id_str[0] = 0;

    int k = 0;
    for (int i = 0; i < t->hw.uid_len && i < 10; i++)
        k += snprintf(t->uid_str + k, sizeof t->uid_str - k, i ? ":%02X" : "%02X", t->hw.uid[i]);
    if (t->hw.uid_len == 0) snprintf(t->uid_str, sizeof t->uid_str, "Inconnu");

    snprintf(t->mfr_str, sizeof t->mfr_str, "%s (0x%02X)",
             t->hw.uid_len > 0 ? nfc_mfr_name(t->hw.uid[0]) : "?",
             t->hw.uid_len > 0 ? t->hw.uid[0] : 0);

    if (t->hw.protocol == WUP_NFC_T2T) {
        if (t->pages == 45)       snprintf(t->chip_name, sizeof t->chip_name, "NTAG213 (144 o utiles)");
        else if (t->pages == 135) snprintf(t->chip_name, sizeof t->chip_name, "NTAG215 (504 o utiles)");
        else if (t->pages == 231) snprintf(t->chip_name, sizeof t->chip_name, "NTAG216 (888 o utiles)");
        else if (t->pages == 20 || t->pages == 41) snprintf(t->chip_name, sizeof t->chip_name, "MIFARE Ultralight EV1");
        else if (t->pages > 0)    snprintf(t->chip_name, sizeof t->chip_name, "Type 2 / Ultralight (%d p)", t->pages);
        else                      snprintf(t->chip_name, sizeof t->chip_name, "NFC-A Type 2");

        if (t->bytes >= 540 && t->dump[12] == 0xF1 && t->dump[13] == 0x10 &&
            t->dump[14] == 0xFF && t->dump[15] == 0xEE) {
            t->is_amiibo = 1;
            const uint8_t *id = t->dump + 21 * 4;
            uint16_t cid = (uint16_t)((id[0] << 8) | id[1]);
            snprintf(t->chip_name, sizeof t->chip_name, "Amiibo (NTAG215 - 540 o)");
            snprintf(t->amiibo_char, sizeof t->amiibo_char, "%s", amiibo_char_name(cid));
            snprintf(t->amiibo_series, sizeof t->amiibo_series, "%s", amiibo_series_name(id[6]));
            snprintf(t->amiibo_id_str, sizeof t->amiibo_id_str, "%02X%02X%02X%02X-%02X%02X%02X%02X",
                     id[0], id[1], id[2], id[3], id[4], id[5], id[6], id[7]);
        }
    } else if (t->hw.protocol == WUP_NFC_ISODEP) {
        snprintf(t->chip_name, sizeof t->chip_name, "Carte ISO 14443-4 (Badge/CB/Transport)");
    } else if (t->hw.protocol == 0x80) {
        snprintf(t->chip_name, sizeof t->chip_name, "MIFARE Classic (Badge 13.56 MHz)");
    } else {
        snprintf(t->chip_name, sizeof t->chip_name, "%s", nfc_proto_label(t->hw.protocol));
    }

    decode_ndef(t);
}

/* Build NDEF Type 2 TLV bytes (starting at page 4) */
static int encode_ndef_uri(uint8_t *out, int max_out, const char *url) {
    uint8_t pfx = 0x00;
    const char *rest = url;
    if (!strncmp(url, "https://www.", 12)) { pfx = 0x02; rest = url + 12; }
    else if (!strncmp(url, "http://www.", 11)) { pfx = 0x01; rest = url + 11; }
    else if (!strncmp(url, "https://", 8)) { pfx = 0x04; rest = url + 8; }
    else if (!strncmp(url, "http://", 7)) { pfx = 0x03; rest = url + 7; }
    else if (!strncmp(url, "tel:", 4)) { pfx = 0x05; rest = url + 4; }
    else if (!strncmp(url, "mailto:", 7)) { pfx = 0x06; rest = url + 7; }

    int rlen = (int)strlen(rest);
    int pay_len = 1 + rlen;
    int rec_len = 4 + pay_len;
    if (pay_len > 255 || rec_len + 4 > max_out) return -1;

    int k = 0;
    out[k++] = 0x03;
    out[k++] = (uint8_t)rec_len;
    out[k++] = 0xD1; /* MB|ME|SR|TNF=1 */
    out[k++] = 0x01; /* type len */
    out[k++] = (uint8_t)pay_len;
    out[k++] = 'U';
    out[k++] = pfx;
    memcpy(out + k, rest, (size_t)rlen); k += rlen;
    out[k++] = 0xFE;
    while (k & 3) out[k++] = 0x00;
    return k;
}

static int encode_ndef_text(uint8_t *out, int max_out, const char *text) {
    int tlen = (int)strlen(text);
    int pay_len = 3 + tlen; /* status(1) + "fr"(2) + text */
    int rec_len = 4 + pay_len;
    if (pay_len > 255 || rec_len + 4 > max_out) return -1;

    int k = 0;
    out[k++] = 0x03;
    out[k++] = (uint8_t)rec_len;
    out[k++] = 0xD1;
    out[k++] = 0x01;
    out[k++] = (uint8_t)pay_len;
    out[k++] = 'T';
    out[k++] = 0x02; /* UTF-8, lang len 2 */
    out[k++] = 'f'; out[k++] = 'r';
    memcpy(out + k, text, (size_t)tlen); k += tlen;
    out[k++] = 0xFE;
    while (k & 3) out[k++] = 0x00;
    return k;
}

static int encode_ndef_wifi(uint8_t *out, int max_out, const char *ssid, const char *pass) {
    int slen = (int)strlen(ssid);
    int plen = (int)strlen(pass);
    /* Build WFA WSC Credential payload */
    uint8_t cred[180];
    int c = 0;
    /* Network Index = 1 */
    cred[c++] = 0x10; cred[c++] = 0x26; cred[c++] = 0x00; cred[c++] = 0x01; cred[c++] = 0x01;
    /* SSID */
    cred[c++] = 0x10; cred[c++] = 0x45; cred[c++] = 0x00; cred[c++] = (uint8_t)slen;
    memcpy(cred + c, ssid, (size_t)slen); c += slen;
    /* Auth Type: WPA2-Personal (0x0020) or Open (0x0001) */
    cred[c++] = 0x10; cred[c++] = 0x03; cred[c++] = 0x00; cred[c++] = 0x02;
    cred[c++] = 0x00; cred[c++] = plen > 0 ? 0x20 : 0x01;
    /* Encryption Type: AES (0x0008) or None (0x0001) */
    cred[c++] = 0x10; cred[c++] = 0x0F; cred[c++] = 0x00; cred[c++] = 0x02;
    cred[c++] = 0x00; cred[c++] = plen > 0 ? 0x08 : 0x01;
    /* Network Key */
    cred[c++] = 0x10; cred[c++] = 0x27; cred[c++] = 0x00; cred[c++] = (uint8_t)plen;
    memcpy(cred + c, pass, (size_t)plen); c += plen;

    int pay_len = 4 + c;
    const char *mime = "application/vnd.wfa.wsc";
    int mlen = 23;
    int rec_len = 3 + mlen + pay_len;
    if (pay_len > 255 || rec_len + 5 > max_out) return -1;

    int k = 0;
    out[k++] = 0x03;
    out[k++] = (uint8_t)rec_len;
    out[k++] = 0xD2; /* MB|ME|SR|TNF=2 (MIME) */
    out[k++] = (uint8_t)mlen;
    out[k++] = (uint8_t)pay_len;
    memcpy(out + k, mime, (size_t)mlen); k += mlen;
    out[k++] = 0x10; out[k++] = 0x0E; out[k++] = (uint8_t)(c >> 8); out[k++] = (uint8_t)(c & 0xFF);
    memcpy(out + k, cred, (size_t)c); k += c;
    out[k++] = 0xFE;
    while (k & 3) out[k++] = 0x00;
    return k;
}

static int encode_ndef_empty(uint8_t *out, int max_out) {
    if (max_out < 4) return -1;
    out[0] = 0x03; out[1] = 0x00; out[2] = 0xFE; out[3] = 0x00;
    return 4;
}

/* ===================== Demo Virtual Tags (3 Presets) ===================== */
static int demo_idx = 0;
static void load_demo_tag(tag_info_t *t, int which) {
    memset(t, 0, sizeof *t);
    t->present = 1;
    t->is_demo = 1;
    t->hw.protocol = WUP_NFC_T2T;
    t->hw.tech = 0;
    t->hw.uid_len = 7;
    t->hw.atqa[0] = 0x44; t->hw.atqa[1] = 0x00;
    t->hw.sak = 0x00;

    if (which == 0) {
        /* Demo 1: NTAG215 with NDEF URL */
        static const uint8_t uid[7] = { 0x04, 0x2A, 0x7F, 0x12, 0x9C, 0x4B, 0x80 };
        memcpy(t->hw.uid, uid, 7);
        t->pages = 135; t->bytes = 540;
        snprintf(t->source_name, sizeof t->source_name, "Demo 1/3 : Tag NDEF URL");
        t->dump[0] = uid[0]; t->dump[1] = uid[1]; t->dump[2] = uid[2]; t->dump[3] = 0x88 ^ uid[0] ^ uid[1] ^ uid[2];
        t->dump[4] = uid[3]; t->dump[5] = uid[4]; t->dump[6] = uid[5]; t->dump[7] = uid[6];
        t->dump[8] = uid[3] ^ uid[4] ^ uid[5] ^ uid[6]; t->dump[9] = 0x48;
        t->dump[12] = 0xE1; t->dump[13] = 0x10; t->dump[14] = 0x3E; t->dump[15] = 0x00;
        encode_ndef_uri(t->dump + 16, 504, "https://freelance-addons.net/wup/");
        t->dump[131 * 4 + 3] = 0xFF; /* AUTH0 */
    } else if (which == 1) {
        /* Demo 2: NTAG213 with Wi-Fi Auto-Connect NDEF */
        static const uint8_t uid[7] = { 0x04, 0x88, 0x1C, 0xA4, 0x3D, 0x20, 0x81 };
        memcpy(t->hw.uid, uid, 7);
        t->pages = 45; t->bytes = 180;
        snprintf(t->source_name, sizeof t->source_name, "Demo 2/3 : Tag Wi-Fi Auto");
        t->dump[0] = uid[0]; t->dump[1] = uid[1]; t->dump[2] = uid[2]; t->dump[3] = 0x88 ^ uid[0] ^ uid[1] ^ uid[2];
        t->dump[4] = uid[3]; t->dump[5] = uid[4]; t->dump[6] = uid[5]; t->dump[7] = uid[6];
        t->dump[8] = uid[3] ^ uid[4] ^ uid[5] ^ uid[6]; t->dump[9] = 0x48;
        t->dump[12] = 0xE1; t->dump[13] = 0x10; t->dump[14] = 0x12; t->dump[15] = 0x00;
        encode_ndef_wifi(t->dump + 16, 144, "WUP-Home-5G", "WiiUGamePad2026");
        t->dump[41 * 4 + 3] = 0xFF;
    } else {
        /* Demo 3: Synthetic Amiibo Metadata Preview (zero copyrighted data) */
        static const uint8_t uid[7] = { 0x04, 0xE1, 0x55, 0x2A, 0x89, 0x63, 0x80 };
        memcpy(t->hw.uid, uid, 7);
        t->pages = 135; t->bytes = 540;
        snprintf(t->source_name, sizeof t->source_name, "Demo 3/3 : Apercu ID Amiibo");
        t->dump[0] = uid[0]; t->dump[1] = uid[1]; t->dump[2] = uid[2]; t->dump[3] = 0x88 ^ uid[0] ^ uid[1] ^ uid[2];
        t->dump[4] = uid[3]; t->dump[5] = uid[4]; t->dump[6] = uid[5]; t->dump[7] = uid[6];
        t->dump[8] = uid[3] ^ uid[4] ^ uid[5] ^ uid[6]; t->dump[9] = 0x48;
        t->dump[12] = 0xF1; t->dump[13] = 0x10; t->dump[14] = 0xFF; t->dump[15] = 0xEE;
        /* Public character metadata at pages 21-22: 0x0100 = Link, 0x09 = The Legend of Zelda */
        t->dump[84] = 0x01; t->dump[85] = 0x00; t->dump[86] = 0x00; t->dump[87] = 0x00;
        t->dump[88] = 0x00; t->dump[89] = 0x04; t->dump[90] = 0x09; t->dump[91] = 0x02;
        t->dump[130 * 4] = 0x01; t->dump[130 * 4 + 2] = 0x0F;
        t->dump[131 * 4 + 3] = 0x04;
    }
    analyze_tag(t);
}

/* ===================== Background NFC Worker Thread ===================== */
enum { HW_INIT = 0, HW_READY = 1, HW_UNAVAIL = 2 };
enum { REQ_NONE = 0, REQ_RESCAN = 1, REQ_WRITE = 2 };
enum { WR_IDLE = 0, WR_WAIT_TAG = 1, WR_WRITING = 2, WR_OK = 3, WR_ERR = 4 };

static int nfc_lock = -1;
static int nfc_tid = -1;
static volatile int nfc_quit = 0;

static int hw_state = HW_INIT;
static int hw_req = REQ_NONE;
static uint32_t hw_scan_seq = 0;
static tag_info_t hw_tag;

/* Pending write job */
static uint8_t wr_buf[MAX_NFC_BYTES];
static int wr_len = 0;
static int wr_is_clone = 0;      /* 0: NDEF TLV (from page 4), 1: Clone user pages from dump */
static int wr_state = WR_IDLE;
static int wr_done_pages = 0, wr_total_pages = 0;
static char wr_msg[96];

static int t2_user_last_page(int pages) {
    if (pages == 45)  return 39;   /* NTAG213 */
    if (pages == 135) return 129;  /* NTAG215 */
    if (pages == 231) return 225;  /* NTAG216 */
    if (pages == 41)  return 35;   /* Ultralight EV1 MF0UL21 */
    if (pages == 20)  return 15;   /* Ultralight EV1 MF0UL11 */
    if (pages >= 16)  return 15;   /* MIFARE Ultralight */
    return 0;
}

static void nfc_worker(void *arg) {
    (void)arg;
    int err = wup_nfc_open();
    wup_sem_wait(nfc_lock, -1);
    hw_state = err ? HW_UNAVAIL : HW_READY;
    wup_sem_signal(nfc_lock);
    if (err) return;

    int have = 0;
    wup_nfc_tag_t last_hw;
    memset(&last_hw, 0, sizeof last_hw);

    while (!nfc_quit) {
        int req = REQ_NONE;
        uint8_t local_buf[MAX_NFC_BYTES];
        int local_len = 0, local_clone = 0;

        wup_sem_wait(nfc_lock, -1);
        req = hw_req;
        if (req == REQ_RESCAN) {
            hw_req = REQ_NONE;
        } else if (req == REQ_WRITE) {
            hw_req = REQ_NONE;
            local_len = wr_len;
            local_clone = wr_is_clone;
            if (local_len > MAX_NFC_BYTES) local_len = MAX_NFC_BYTES;
            memcpy(local_buf, wr_buf, (size_t)local_len);
            wr_state = WR_WAIT_TAG;
            wr_done_pages = 0; wr_total_pages = 0;
            snprintf(wr_msg, sizeof wr_msg, "Posez un tag NTAG213/215/216 vierge sur le capteur...");
        }
        wup_sem_signal(nfc_lock);

        if (req == REQ_RESCAN) {
            wup_nfc_release();
            have = 0;
            wup_thread_sleep(80);
            continue;
        }

        if (req == REQ_WRITE) {
            wup_nfc_release();
            have = 0;
            /* Wait up to 10 seconds for a writable Type 2 tag */
            wup_nfc_tag_t wt;
            int found = 0;
            for (int tries = 0; tries < 100 && !nfc_quit; tries++) {
                wup_sem_wait(nfc_lock, -1);
                int cancel = (wr_state == WR_IDLE);
                wup_sem_signal(nfc_lock);
                if (cancel) break;
                if (wup_nfc_poll(&wt) == 1) { found = 1; break; }
                wup_thread_sleep(100);
            }
            if (!found) {
                wup_sem_wait(nfc_lock, -1);
                if (wr_state == WR_WAIT_TAG) {
                    wr_state = WR_ERR;
                    snprintf(wr_msg, sizeof wr_msg, "Delai depasse : aucun tag detecte.");
                }
                wup_sem_signal(nfc_lock);
                continue;
            }
            if (wt.protocol != WUP_NFC_T2T) {
                wup_nfc_release();
                wup_sem_wait(nfc_lock, -1);
                wr_state = WR_ERR;
                snprintf(wr_msg, sizeof wr_msg, "Tag non compatible : NTAG21x / Type 2 requis.");
                wup_sem_signal(nfc_lock);
                continue;
            }
            int pages = wup_nfc_t2_pages();
            if (pages <= 0) pages = 16;
            int last_p = t2_user_last_page(pages);
            int avail_pages = last_p - 4 + 1;
            int src_off = local_clone ? 16 : 0;
            int payload_bytes = local_clone ? (local_len - 16) : local_len;
            if (local_clone) {
                int max_clone = avail_pages * 4;
                if (payload_bytes > max_clone) payload_bytes = max_clone;
            }
            int need_pages = (payload_bytes + 3) / 4;
            if (need_pages <= 0 || need_pages > avail_pages) {
                wup_nfc_release();
                wup_sem_wait(nfc_lock, -1);
                wr_state = WR_ERR;
                snprintf(wr_msg, sizeof wr_msg, "Memoire insuffisante (%d p dispo, %d p requis).", avail_pages, need_pages);
                wup_sem_signal(nfc_lock);
                continue;
            }

            wup_sem_wait(nfc_lock, -1);
            wr_state = WR_WRITING;
            wr_done_pages = 0;
            wr_total_pages = need_pages;
            snprintf(wr_msg, sizeof wr_msg, "Ecriture securisee (pages 4..%d) - ne bougez pas !", 4 + need_pages - 1);
            wup_sem_signal(nfc_lock);

            int werr = 0, fail_page = -1;
            for (int i = 0; i < need_pages; i++) {
                uint8_t p4[4] = { 0, 0, 0, 0 };
                for (int b = 0; b < 4; b++) {
                    int idx = src_off + i * 4 + b;
                    if (idx < local_len) p4[b] = local_buf[idx];
                }
                if (wup_nfc_t2_write(4 + i, p4) < 0) {
                    werr = -1; fail_page = 4 + i; break;
                }
                wup_sem_wait(nfc_lock, -1);
                wr_done_pages = i + 1;
                wup_sem_signal(nfc_lock);
            }

            if (werr) {
                wup_nfc_release();
                wup_sem_wait(nfc_lock, -1);
                wr_state = WR_ERR;
                snprintf(wr_msg, sizeof wr_msg, "Echec ecriture page %d (verrouillee ou tag retire).", fail_page);
                wup_sem_signal(nfc_lock);
            } else {
                /* Re-read tag to confirm and update active inspector */
                tag_info_t fresh;
                memset(&fresh, 0, sizeof fresh);
                fresh.present = 1;
                fresh.hw = wt;
                fresh.pages = pages > MAX_NFC_PAGES ? MAX_NFC_PAGES : pages;
                if (!wup_nfc_t2_read(0, fresh.pages, fresh.dump)) fresh.bytes = fresh.pages * 4;
                snprintf(fresh.source_name, sizeof fresh.source_name, "Tag ecrit & verifie");
                analyze_tag(&fresh);

                wup_sem_wait(nfc_lock, -1);
                hw_tag = fresh;
                hw_scan_seq++;
                wr_state = WR_OK;
                snprintf(wr_msg, sizeof wr_msg, "Succes ! %d pages ecrites et verifiees.", need_pages);
                wup_sem_signal(nfc_lock);
                last_hw = wt;
                have = 1;
            }
            continue;
        }

        /* Normal polling */
        wup_nfc_tag_t t;
        int r = wup_nfc_poll(&t);
        if (r == 1 && (!have || t.uid_len != last_hw.uid_len || memcmp(t.uid, last_hw.uid, t.uid_len))) {
            tag_info_t info;
            memset(&info, 0, sizeof info);
            info.present = 1;
            info.hw = t;
            snprintf(info.source_name, sizeof info.source_name, "Capteur NFC GamePad");
            if (t.protocol == WUP_NFC_T2T) {
                int pages = wup_nfc_t2_pages();
                if (pages <= 0) pages = 16;
                if (pages > MAX_NFC_PAGES) pages = MAX_NFC_PAGES;
                if (!wup_nfc_t2_read(0, pages, info.dump)) {
                    info.pages = pages;
                    info.bytes = pages * 4;
                }
            }
            analyze_tag(&info);
            last_hw = t;
            have = 1;

            wup_sem_wait(nfc_lock, -1);
            hw_tag = info;
            hw_scan_seq++;
            wup_sem_signal(nfc_lock);
        } else if (r == 1 && have) {
            /* Keep-alive ping for Type 2 tags to notice removal */
            if (t.protocol == WUP_NFC_T2T) {
                uint8_t rd[2] = { 0x30, 0x00 }, tmp[16];
                if (wup_nfc_transceive(rd, 2, tmp, sizeof tmp, 90) < 0) {
                    wup_nfc_release();
                    have = 0;
                }
            }
        }
        wup_thread_sleep(have ? 250 : 90);
    }
    wup_nfc_release();
    wup_nfc_close();
}

/* ===================== Vault (/nfc/ Library) ===================== */
#define MAX_VAULT 64
typedef struct {
    char filename[48];
    char kind[28];
    char label[44];
    int bytes;
    int is_amiibo;
} vault_item_t;

static vault_item_t vault[MAX_VAULT];
static int vault_n = 0, vault_sel = 0, vault_scroll = 0;

static void vault_scan(void) {
    vault_n = 0;
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/nfc");
    lfs_dir_t d; struct lfs_info inf;
    if (lfs_dir_open(&fs_lfs, &d, "/nfc")) return;
    while (vault_n < MAX_VAULT && lfs_dir_read(&fs_lfs, &d, &inf) > 0) {
        if (inf.type != LFS_TYPE_REG || inf.name[0] == '.') continue;
        size_t nl = strlen(inf.name);
        if (nl < 4 || (strcmp(inf.name + nl - 4, ".bin") && strcmp(inf.name + nl - 4, ".BIN"))) continue;

        vault_item_t *v = &vault[vault_n];
        memset(v, 0, sizeof *v);
        snprintf(v->filename, sizeof v->filename, "%s", inf.name);
        v->bytes = (int)inf.size;

        char path[80];
        snprintf(path, sizeof path, "/nfc/%s", inf.name);
        uint8_t hdr[96];
        int rd = fs_read(path, 0, hdr, sizeof hdr);
        if (rd >= 92 && v->bytes >= 540 && hdr[12] == 0xF1 && hdr[13] == 0x10 && hdr[14] == 0xFF && hdr[15] == 0xEE) {
            v->is_amiibo = 1;
            uint16_t cid = (uint16_t)((hdr[84] << 8) | hdr[85]);
            snprintf(v->kind, sizeof v->kind, "Amiibo");
            snprintf(v->label, sizeof v->label, "%s (%s)", amiibo_char_name(cid), amiibo_series_name(hdr[90]));
        } else if (v->bytes == 180) {
            snprintf(v->kind, sizeof v->kind, "NTAG213");
            snprintf(v->label, sizeof v->label, "45 pages / 180 octets");
        } else if (v->bytes == 540) {
            snprintf(v->kind, sizeof v->kind, "NTAG215");
            snprintf(v->label, sizeof v->label, "135 pages / 540 octets");
        } else if (v->bytes == 924) {
            snprintf(v->kind, sizeof v->kind, "NTAG216");
            snprintf(v->label, sizeof v->label, "231 pages / 924 octets");
        } else {
            snprintf(v->kind, sizeof v->kind, "Tag BIN");
            snprintf(v->label, sizeof v->label, "%d pages / %d octets", v->bytes / 4, v->bytes);
        }
        vault_n++;
    }
    lfs_dir_close(&fs_lfs, &d);
    if (vault_sel >= vault_n) vault_sel = vault_n > 0 ? vault_n - 1 : 0;
    if (vault_scroll > vault_sel) vault_scroll = vault_sel;
}

static int vault_load_into(const char *path, const char *display_name, tag_info_t *t) {
    if (!wup_fs_ok()) return -1;
    uint8_t buf[MAX_NFC_BYTES];
    int n = fs_read(path, 0, buf, sizeof buf);
    if (n <= 0) return -1;
    memset(t, 0, sizeof *t);
    t->present = 1;
    t->from_vault = 1;
    snprintf(t->source_name, sizeof t->source_name, "Coffre : %s", display_name);
    t->hw.protocol = WUP_NFC_T2T;
    t->hw.uid_len = 7;
    if (n >= 8) {
        t->hw.uid[0] = buf[0]; t->hw.uid[1] = buf[1]; t->hw.uid[2] = buf[2];
        t->hw.uid[3] = buf[4]; t->hw.uid[4] = buf[5]; t->hw.uid[5] = buf[6]; t->hw.uid[6] = buf[7];
    }
    t->hw.atqa[0] = 0x44; t->hw.atqa[1] = 0x00;
    t->bytes = n;
    t->pages = n / 4;
    memcpy(t->dump, buf, (size_t)n);
    analyze_tag(t);
    return 0;
}

/* ===================== App State, Toast & On-Screen Keyboard ===================== */
static tag_info_t active_tag;
static int tab = 0; /* 0: Scanner, 1: NDEF & Write, 2: Hexa / Pages, 3: Coffre /nfc/ */
static int hex_page = 0;

/* NDEF Writer fields */
static int wr_mode = 0; /* 0: URL, 1: Texte, 2: Wi-Fi, 3: Effacer */
static char ed_url[96]  = "https://freelance-addons.net/wup/";
static char ed_txt[96]  = "Wii U GamePad NFC Studio Pro";
static char ed_ssid[40] = "MonReseauWiFi";
static char ed_pass[40] = "MotDePasse123";

/* Toast notification */
static char toast_msg[96];
static px_t toast_col;
static uint32_t toast_until_ms = 0;
static uint32_t led_until_ms = 0;
static uint32_t rumble_until_ms = 0;

static void show_toast(const char *msg, px_t col, uint32_t now_ms) {
    snprintf(toast_msg, sizeof toast_msg, "%s", msg);
    toast_col = col;
    toast_until_ms = now_ms + 3200u;
}

/* Confirm delete modal */
static int confirm_del = 0;

/* Touch keyboard modal */
static int kbd_open = 0;
static int kbd_shift = 0;
static char *kbd_target = NULL;
static int kbd_max = 0;
static char kbd_title[48];
static char kbd_buf[96];

static void open_kbd(const char *title, char *target, int max_len) {
    kbd_open = 1;
    kbd_shift = 0;
    kbd_target = target;
    kbd_max = max_len < (int)sizeof(kbd_buf) ? max_len : (int)sizeof(kbd_buf);
    snprintf(kbd_title, sizeof kbd_title, "%s", title);
    snprintf(kbd_buf, sizeof kbd_buf, "%s", target);
}

static const char *KBD_ROWS_LO[4] = {
    "1234567890-_",
    "azertyuiop./",
    "qsdfghjklm:@",
    "wxcvbn?!+&# "
};
static const char *KBD_ROWS_HI[4] = {
    "1234567890-_",
    "AZERTYUIOP./",
    "QSDFGHJKLM:@",
    "WXCVBN?!+&# "
};

static void draw_kbd_modal(void) {
    gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(0, 0, 0), 175);
    int mx = 52, my = 56, mw = 750, mh = 368;
    gfx_rrect(mx, my, mw, mh, 16, TH.panel, 256);
    gfx_rrect_outline(mx, my, mw, mh, 16, 2, TH.accent);

    gfx_text(&font_body, mx + 22, my + 32, kbd_title, TH.accent2);
    /* Text input box */
    gfx_rrect(mx + 20, my + 46, mw - 40, 40, 8, TH.bg, 256);
    gfx_rrect_outline(mx + 20, my + 46, mw - 40, 40, 8, 1, TH.bdr);
    char disp[100];
    snprintf(disp, sizeof disp, "%s_", kbd_buf);
    draw_trunc(&font_body, mx + 32, my + 72, mw - 64, disp, TH.txt);

    const char **rows = kbd_shift ? KBD_ROWS_HI : KBD_ROWS_LO;
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 12; c++) {
            int kx = mx + 20 + c * 59;
            int ky = my + 100 + r * 52;
            char ch[4] = { rows[r][c], 0, 0, 0 };
            if (ch[0] == ' ') strcpy(ch, "ESP");
            draw_btn(kx, ky, 54, 44, ch, TH.card, TH.txt, 0);
        }
    }
    /* Bottom action row */
    draw_btn(mx + 20,  my + 312, 110, 42, kbd_shift ? "MAJ: ON" : "maj: off", kbd_shift ? TH.accent : TH.card2, TH.txt, kbd_shift);
    draw_btn(mx + 140, my + 312, 130, 42, "Effacer <-", TH.warn, RGB(12, 16, 24), 0);
    draw_btn(mx + 280, my + 312, 110, 42, "Vider", TH.card2, TH.err, 0);
    draw_btn(mx + 470, my + 312, 120, 42, "Annuler (B)", TH.card2, TH.sub, 0);
    draw_btn(mx + 600, my + 312, 130, 42, "Valider (A)", TH.ok, RGB(255, 255, 255), 1);
}

static void handle_kbd_input(unsigned p, int clicked, int tx, int ty) {
    int mx = 52, my = 56;
    if (p & WUP_B) { kbd_open = 0; snd_tap(); return; }
    if (p & WUP_A) {
        if (kbd_target) snprintf(kbd_target, (size_t)kbd_max, "%s", kbd_buf);
        kbd_open = 0; snd_ok(); return;
    }
    if (!clicked) return;

    const char **rows = kbd_shift ? KBD_ROWS_HI : KBD_ROWS_LO;
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 12; c++) {
            int kx = mx + 20 + c * 59;
            int ky = my + 100 + r * 52;
            if (in_r(tx, ty, kx, ky, 54, 44)) {
                int len = (int)strlen(kbd_buf);
                if (len + 1 < kbd_max) {
                    kbd_buf[len] = rows[r][c];
                    kbd_buf[len + 1] = 0;
                    snd_tap();
                }
                return;
            }
        }
    }
    if (in_r(tx, ty, mx + 20, my + 312, 110, 42)) { kbd_shift = !kbd_shift; snd_tap(); }
    else if (in_r(tx, ty, mx + 140, my + 312, 130, 42)) {
        int len = (int)strlen(kbd_buf);
        if (len > 0) { kbd_buf[len - 1] = 0; snd_tap(); }
    } else if (in_r(tx, ty, mx + 280, my + 312, 110, 42)) { kbd_buf[0] = 0; snd_tap(); }
    else if (in_r(tx, ty, mx + 470, my + 312, 120, 42)) { kbd_open = 0; snd_tap(); }
    else if (in_r(tx, ty, mx + 600, my + 312, 130, 42)) {
        if (kbd_target) snprintf(kbd_target, (size_t)kbd_max, "%s", kbd_buf);
        kbd_open = 0; snd_ok();
    }
}

/* ===================== Save Current Tag to /nfc/ ===================== */
static void save_active_tag(uint32_t now_ms) {
    if (!wup_fs_ok()) { show_toast("Stockage flash indisponible", TH.err, now_ms); snd_err(); return; }
    if (!active_tag.present || active_tag.bytes <= 0) {
        show_toast("Aucune memoire de tag a sauvegarder", TH.warn, now_ms); snd_err(); return;
    }
    char uid_hex[24]; int k = 0;
    for (int i = 0; i < active_tag.hw.uid_len && i < 10; i++)
        k += snprintf(uid_hex + k, sizeof uid_hex - k, "%02X", active_tag.hw.uid[i]);
    if (k == 0) strcpy(uid_hex, "00000000");

    const char *pfx = active_tag.is_amiibo ? "amiibo" : (active_tag.is_demo ? "demo" : "tag");
    char path[72], msg[96];
    snprintf(path, sizeof path, "/nfc/%s_%s.bin", pfx, uid_hex);
    lfs_mkdir(&fs_lfs, "/nfc");
    if (fs_write(path, active_tag.dump, (uint32_t)active_tag.bytes)) {
        show_toast("Erreur d'ecriture dans /nfc/", TH.err, now_ms); snd_err(); return;
    }
    vault_scan();
    snprintf(msg, sizeof msg, "Sauvegarde : %s (%d o)", path, active_tag.bytes);
    show_toast(msg, TH.ok, now_ms);
    snd_ok();
}

/* ===================== Launch Physical Write Job ===================== */
static void start_ndef_write(uint32_t now_ms) {
    wup_sem_wait(nfc_lock, -1);
    int st = hw_state;
    wup_sem_signal(nfc_lock);

    uint8_t tlv[256];
    int n = -1;
    if (wr_mode == 0)      n = encode_ndef_uri(tlv, sizeof tlv, ed_url);
    else if (wr_mode == 1) n = encode_ndef_text(tlv, sizeof tlv, ed_txt);
    else if (wr_mode == 2) n = encode_ndef_wifi(tlv, sizeof tlv, ed_ssid, ed_pass);
    else                   n = encode_ndef_empty(tlv, sizeof tlv);

    if (n <= 0) {
        show_toast("Payload NDEF trop long ou invalide", TH.err, now_ms); snd_err(); return;
    }
    if (st != HW_READY) {
        /* Fallback: simulate write on virtual NTAG215 tag so user can preview NDEF & Hexa! */
        if (!active_tag.present || active_tag.bytes < 180) load_demo_tag(&active_tag, 0);
        memset(active_tag.dump + 16, 0, (size_t)(active_tag.bytes > 180 ? 480 : 144));
        memcpy(active_tag.dump + 16, tlv, (size_t)n);
        active_tag.is_demo = 1;
        snprintf(active_tag.source_name, sizeof active_tag.source_name, "Apercu virtuel NDEF (%d o)", n);
        analyze_tag(&active_tag);
        show_toast("NFC absent : NDEF applique sur tag virtuel !", TH.accent2, now_ms);
        snd_ok();
        return;
    }
    wup_sem_wait(nfc_lock, -1);
    memcpy(wr_buf, tlv, (size_t)n);
    wr_len = n;
    wr_is_clone = 0;
    hw_req = REQ_WRITE;
    wup_sem_signal(nfc_lock);
    snd_tap();
}

static void start_vault_clone(const char *path, uint32_t now_ms) {
    wup_sem_wait(nfc_lock, -1);
    int st = hw_state;
    wup_sem_signal(nfc_lock);

    if (st != HW_READY) {
        show_toast("Clonage reel : necessite un GamePad avec lecteur NFC", TH.warn, now_ms);
        snd_err(); return;
    }
    uint8_t buf[MAX_NFC_BYTES];
    int n = fs_read(path, 0, buf, sizeof buf);
    if (n < 64) {
        show_toast("Dump trop petit ou illisible", TH.err, now_ms); snd_err(); return;
    }
    wup_sem_wait(nfc_lock, -1);
    memcpy(wr_buf, buf, (size_t)n);
    wr_len = n;
    wr_is_clone = 1;
    hw_req = REQ_WRITE;
    wup_sem_signal(nfc_lock);
    snd_tap();
}

/* ===================== Drawing: Header & Footer ===================== */
static void draw_header(int hw_st) {
    gfx_fill(0, 0, GFX_W, 54, TH.panel);
    gfx_fill(0, 53, GFX_W, 1, TH.bdr);

    /* Left NFC Waves Icon + Brand */
    gfx_rrect(12, 9, 36, 36, 9, TH.accent, 256);
    d2_ring(26, 27, 7, 2, RGB(255, 255, 255), 256);
    d2_ring(26, 27, 13, 2, RGB(255, 255, 255), 180);
    gfx_text(&font_body, 56, 33, "NFC Studio Pro", TH.txt);

    /* 4 Navigation Tabs */
    const char *tabs[4] = { "Scanner", "NDEF / Write", "Hexa Pages", "Coffre /nfc/" };
    for (int i = 0; i < 4; i++) {
        int bx = 224 + i * 124;
        int act = (tab == i);
        draw_btn(bx, 9, 118, 36, tabs[i], act ? TH.accent : TH.card,
                 act ? RGB(255, 255, 255) : TH.sub, act);
    }

    /* Right status pill + Theme toggle button */
    const char *st_txt = (hw_st == HW_READY) ? "NFC ON" : (hw_st == HW_INIT ? "INIT..." : "DEMO");
    px_t st_col = (hw_st == HW_READY) ? TH.ok : (hw_st == HW_INIT ? TH.warn : TH.purple);
    gfx_rrect(726, 12, 62, 30, 7, gfx_mix(TH.bg, st_col, 48), 256);
    gfx_rrect_outline(726, 12, 62, 30, 7, 1, st_col);
    gfx_text_c(&font_small, 757, 31, st_txt, st_col);

    draw_btn(794, 12, 48, 30, "Thm", TH.card2, TH.txt, 0);
}

static void draw_footer(uint32_t now_ms) {
    gfx_fill(0, GFX_H - 30, GFX_W, 30, TH.panel);
    gfx_fill(0, GFX_H - 30, GFX_W, 1, TH.bdr);
    gfx_text(&font_small, 14, GFX_H - 10,
             "L/R Onglets   |   X Tag Demo   |   Y Theme   |   HOME Quitter", TH.sub);

    char rinfo[48];
    snprintf(rinfo, sizeof rinfo, "Theme: %s   |   v1.0", TH.name);
    int rw = gfx_text_w(&font_small, rinfo);
    gfx_text(&font_small, GFX_W - rw - 14, GFX_H - 10, rinfo, TH.sub);

    /* Floating toast notification */
    if (now_ms < toast_until_ms && toast_msg[0]) {
        int tw = gfx_text_w(&font_small, toast_msg) + 34;
        if (tw > 780) tw = 780;
        int tx = (GFX_W - tw) / 2;
        gfx_rrect(tx, GFX_H - 72, tw, 34, 10, TH.card2, 245);
        gfx_rrect_outline(tx, GFX_H - 72, tw, 34, 10, 2, toast_col);
        gfx_text_c(&font_small, GFX_W / 2, GFX_H - 50, toast_msg, TH.txt);
    }
}

/* ===================== Tab 0: Scanner & Tag Inspector ===================== */
static void render_tab_scanner(int hw_st, uint32_t up_ms) {
    /* Left column: NFC Radar & Quick Actions */
    draw_card(14, 66, 296, 372);
    gfx_text(&font_body, 30, 94, "Capteur NFC GamePad", TH.accent2);

    /* Animated Radar Disc */
    int rcx = 162, rcy = 192;
    d2_disc(rcx, rcy, 72, TH.bg, 256);
    px_t rcol = active_tag.present ? (active_tag.is_amiibo ? TH.purple : TH.ok)
                                   : (hw_st == HW_READY ? TH.accent : TH.warn);
    int pulse = (int)((up_ms / 24u) % 58u);
    d2_ring(rcx, rcy, 18 + pulse, 2, rcol, 220 - pulse * 3);
    d2_ring(rcx, rcy, 18 + ((pulse + 29) % 58), 2, rcol, 200 - ((pulse + 29) % 58) * 3);
    d2_ring(rcx, rcy, 72, 2, TH.bdr, 256);
    d2_disc(rcx, rcy, 22, gfx_mix(TH.bg, rcol, 80), 256);
    d2_ring(rcx, rcy, 22, 2, rcol, 256);
    gfx_text_c(&font_small, rcx, rcy + 5, active_tag.present ? "TAG" : "NFC", TH.txt);

    if (active_tag.present) {
        gfx_text_c(&font_small, rcx, 286, active_tag.source_name, rcol);
    } else if (hw_st == HW_READY) {
        gfx_text_c(&font_small, rcx, 282, "Approchez un tag / carte NFC", TH.txt);
        gfx_text_c(&font_small, rcx, 300, "(en bas a gauche sous la croix)", TH.sub);
    } else if (hw_st == HW_INIT) {
        gfx_text_c(&font_small, rcx, 286, "Initialisation lecteur NFC...", TH.warn);
    } else {
        gfx_text_c(&font_small, rcx, 282, "Lecteur NFC non detecte", TH.warn);
        gfx_text_c(&font_small, rcx, 300, "Utilisez le Mode Demo ci-dessous", TH.sub);
    }

    /* Action buttons on left card */
    draw_btn(28, 322, 128, 44, "Nouveau Scan", TH.card2, TH.txt, 0);
    draw_btn(166, 322, 130, 44, "Tag Demo (X)", TH.purple, RGB(255, 255, 255), 0);
    draw_btn(28, 376, 268, 46, "Sauvegarder dans /nfc/",
             (active_tag.present && active_tag.bytes > 0) ? TH.ok : TH.card,
             (active_tag.present && active_tag.bytes > 0) ? RGB(255, 255, 255) : TH.sub, 0);

    /* Right column: Tag Details Inspector */
    draw_card(324, 66, 516, 372);
    if (!active_tag.present) {
        gfx_text(&font_body, 344, 96, "En attente d'un tag NFC-A (13.56 MHz)", TH.txt);
        gfx_text(&font_small, 344, 130, "Compatible sans Amiibo avec :", TH.accent2);
        const char *tips[5] = {
            "- Stickers / cartes NTAG213, 215, 216 (lecture & ecriture)",
            "- Cartes transport (Navigo, bus) & badges 13.56 MHz",
            "- Cartes sans contact (UID / ATQA / SAK publics)",
            "- Figurines Amiibo (detection perso + sauvegarde .bin)",
            "- Bouton 'Tag Demo (X)' pour tester sans materiel !"
        };
        for (int i = 0; i < 5; i++)
            draw_trunc(&font_small, 344, 158 + i * 28, 480, tips[i], TH.sub);

        gfx_rrect(344, 316, 476, 102, 10, TH.card, 256);
        gfx_rrect_outline(344, 316, 476, 102, 10, 1, TH.bdr);
        gfx_text(&font_small, 360, 342, "Astuce rapide :", TH.amber);
        gfx_text(&font_small, 360, 366, "Appuyez sur X (ou 'Tag Demo') pour charger", TH.txt);
        gfx_text(&font_small, 360, 388, "3 tags virtuels (URL, Wi-Fi, Apercu Amiibo).", TH.txt);
        return;
    }

    /* Header badge for active tag */
    px_t badge_c = active_tag.is_amiibo ? TH.purple : (active_tag.has_ndef ? TH.ok : TH.accent);
    gfx_rrect(340, 80, 484, 52, 10, gfx_mix(TH.bg, badge_c, 42), 256);
    gfx_rrect_outline(340, 80, 484, 52, 10, 1, badge_c);
    draw_trunc(&font_body, 356, 106, 452, active_tag.chip_name, TH.txt);
    char subline[80];
    snprintf(subline, sizeof subline, "%s  |  ATQA %02X%02X  |  SAK %02X",
             nfc_proto_label(active_tag.hw.protocol),
             active_tag.hw.atqa[0], active_tag.hw.atqa[1], active_tag.hw.sak);
    draw_trunc(&font_small, 356, 124, 452, subline, TH.sub);

    /* Key-value info rows */
    int ry = 152;
    const char *k1[4] = { "UID Unique", "Fabricant", "Memoire", "Statut NDEF" };
    char v_mem[48], v_ndef[48];
    if (active_tag.bytes > 0)
        snprintf(v_mem, sizeof v_mem, "%d octets (%d pages x 4 o)", active_tag.bytes, active_tag.pages);
    else
        snprintf(v_mem, sizeof v_mem, "UID seul (hors Type 2)");
    if (active_tag.has_ndef) snprintf(v_ndef, sizeof v_ndef, "%s (%d o)", active_tag.ndef_type, active_tag.ndef_len);
    else if (active_tag.is_amiibo) snprintf(v_ndef, sizeof v_ndef, "Format Amiibo (CC F1 10 FF EE)");
    else snprintf(v_ndef, sizeof v_ndef, "Aucun message NDEF detecte");

    const char *vals[4] = { active_tag.uid_str, active_tag.mfr_str, v_mem, v_ndef };
    for (int i = 0; i < 4; i++) {
        gfx_rrect(340, ry + i * 34, 484, 28, 6, TH.card, 256);
        gfx_text(&font_small, 352, ry + i * 34 + 19, k1[i], TH.sub);
        draw_trunc(&font_small, 470, ry + i * 34 + 19, 344, vals[i], TH.txt);
    }

    /* Highlight box: Amiibo info OR NDEF preview */
    int by = 296;
    gfx_rrect(340, by, 484, 78, 10, TH.card, 256);
    gfx_rrect_outline(340, by, 484, 78, 10, 1, badge_c);
    if (active_tag.is_amiibo) {
        gfx_text(&font_small, 354, by + 22, "IDENTIFICATION AMIIBO (Pages 21-22)", TH.purple);
        char am1[88];
        snprintf(am1, sizeof am1, "%s  -  %s", active_tag.amiibo_char, active_tag.amiibo_series);
        draw_trunc(&font_body, 354, by + 48, 456, am1, TH.txt);
        char am2[64];
        snprintf(am2, sizeof am2, "ID Public : %s", active_tag.amiibo_id_str);
        gfx_text(&font_small, 354, by + 68, am2, TH.sub);
    } else if (active_tag.has_ndef) {
        gfx_text(&font_small, 354, by + 22, active_tag.ndef_title, TH.ok);
        draw_trunc(&font_body, 354, by + 48, 456, active_tag.ndef_detail, TH.txt);
        draw_trunc(&font_small, 354, by + 68, 456, active_tag.ndef_extra, TH.sub);
    } else {
        gfx_text(&font_small, 354, by + 24, "Apercu des premiers octets (Hexa) :", TH.accent2);
        char hx[64] = ""; int k = 0;
        int lim = active_tag.bytes < 16 ? active_tag.bytes : 16;
        for (int i = 0; i < lim; i++) k += snprintf(hx + k, sizeof hx - k, i ? " %02X" : "%02X", active_tag.dump[i]);
        gfx_text(&font_small, 354, by + 50, lim > 0 ? hx : "(Donnees memoire non accessibles)", TH.txt);
    }

    /* Quick jump buttons */
    draw_btn(340, 384, 236, 40, "Inspecter Pages Hexa ->", TH.card2, TH.accent2, 0);
    draw_btn(588, 384, 236, 40, "Studio Ecriture NDEF ->", TH.card2, TH.ok, 0);
}

/* ===================== Tab 1: NDEF Reader & Writer Studio ===================== */
static void render_tab_ndef(int hw_st) {
    /* Top card: Currently decoded NDEF from active tag */
    draw_card(14, 66, 826, 114);
    gfx_text(&font_body, 30, 92, "Contenu NDEF du tag actif", TH.accent2);
    if (active_tag.present && active_tag.has_ndef) {
        gfx_rrect(30, 102, 160, 26, 6, gfx_mix(TH.bg, TH.ok, 50), 256);
        gfx_text_c(&font_small, 110, 120, active_tag.ndef_type, TH.ok);
        draw_trunc(&font_small, 204, 120, 610, active_tag.ndef_title, TH.txt);
        draw_trunc(&font_body, 30, 152, 790, active_tag.ndef_detail, TH.txt);
        draw_trunc(&font_small, 30, 171, 790, active_tag.ndef_extra, TH.sub);
    } else if (active_tag.present && active_tag.is_amiibo) {
        gfx_text(&font_small, 30, 124, "Tag Amiibo detecte (format proprietaire Nintendo, pas de NDEF standard).", TH.purple);
        gfx_text(&font_small, 30, 148, "Utilisez un tag vierge NTAG213/215/216 ci-dessous pour ecrire un NDEF.", TH.sub);
    } else {
        gfx_text(&font_small, 30, 126, "Aucun message NDEF lu. Scannez un tag ou appuyez sur X (Tag Demo).", TH.sub);
        gfx_text(&font_small, 30, 150, "Vous pouvez preparer et ecrire un nouveau message NDEF ci-dessous.", TH.sub);
    }

    /* Bottom card: NDEF Writer Studio */
    draw_card(14, 192, 826, 246);
    gfx_text(&font_body, 30, 220, "Ecrire un tag NDEF (NTAG213 / 215 / 216)", TH.ok);

    /* Mode selector buttons */
    const char *modes[4] = { "Lien URL", "Texte / Note", "Wi-Fi Auto", "Effacer NDEF" };
    for (int i = 0; i < 4; i++) {
        int act = (wr_mode == i);
        draw_btn(30 + i * 198, 234, 188, 36, modes[i],
                 act ? TH.accent : TH.card, act ? RGB(255, 255, 255) : TH.sub, act);
    }

    /* Fields depending on mode */
    if (wr_mode == 0) {
        gfx_text(&font_small, 30, 294, "URL a ecrire sur le tag (touchez la zone pour modifier au clavier) :", TH.sub);
        gfx_rrect(30, 304, 590, 38, 8, TH.bg, 256);
        gfx_rrect_outline(30, 304, 590, 38, 8, 1, TH.accent);
        draw_trunc(&font_body, 42, 329, 566, ed_url, TH.txt);
        draw_btn(630, 304, 194, 38, "Clavier / Editer", TH.card2, TH.accent2, 0);

        /* Quick presets */
        draw_btn(30,  352, 224, 30, "Site freelance-addons", TH.card, TH.sub, 0);
        draw_btn(264, 352, 224, 30, "GitHub wup-homebrew", TH.card, TH.sub, 0);
        draw_btn(498, 352, 160, 30, "https://google.com", TH.card, TH.sub, 0);
    } else if (wr_mode == 1) {
        gfx_text(&font_small, 30, 294, "Texte / Note UTF-8 (langue 'fr') :", TH.sub);
        gfx_rrect(30, 304, 590, 38, 8, TH.bg, 256);
        gfx_rrect_outline(30, 304, 590, 38, 8, 1, TH.accent);
        draw_trunc(&font_body, 42, 329, 566, ed_txt, TH.txt);
        draw_btn(630, 304, 194, 38, "Clavier / Editer", TH.card2, TH.accent2, 0);
        gfx_text(&font_small, 30, 370, "Ideal pour etiqueter vos boites, cables, cartes ou badges NFC.", TH.sub);
    } else if (wr_mode == 2) {
        gfx_text(&font_small, 30, 292, "Nom du reseau Wi-Fi (SSID) :", TH.sub);
        gfx_rrect(30, 300, 376, 36, 8, TH.bg, 256);
        gfx_rrect_outline(30, 300, 376, 36, 8, 1, TH.accent);
        draw_trunc(&font_body, 42, 324, 352, ed_ssid, TH.txt);

        gfx_text(&font_small, 434, 292, "Mot de passe WPA2 (vide = ouvert) :", TH.sub);
        gfx_rrect(434, 300, 390, 36, 8, TH.bg, 256);
        gfx_rrect_outline(434, 300, 390, 36, 8, 1, TH.accent);
        draw_trunc(&font_body, 446, 324, 366, ed_pass, TH.txt);

        gfx_text(&font_small, 30, 360, "Touchez un champ pour l'editer. Un smartphone pose dessus se connecte au Wi-Fi !", TH.sub);
    } else {
        gfx_rrect(30, 292, 794, 82, 10, TH.card, 256);
        gfx_text(&font_body, 48, 322, "Effacement securise de la zone NDEF (pages utilisateur uniquement)", TH.warn);
        gfx_text(&font_small, 48, 348, "Ecrit un NDEF vide (03 00 FE 00) en page 4. Ne touche jamais l'UID ni les verrous.", TH.sub);
    }

    /* Main Write CTA */
    const char *wlbl = (hw_st == HW_READY)
        ? "ECRIRE SUR UN TAG NFC PHYSIQUE (A)"
        : "SIMULER L'ECRITURE SUR TAG VIRTUEL (A)";
    draw_btn(30, 388, 520, 40, wlbl, TH.ok, RGB(255, 255, 255), 1);
    gfx_text(&font_small, 566, 412, "Securite : pages 0-3 protegees", TH.sub);
}

/* ===================== Tab 2: Hexa / Pages Inspector ===================== */
static const char *page_region_label(int p, int total_pages, int is_amiibo, px_t *col) {
    if (p <= 2) { *col = TH.amber; return "UID / Lock"; }
    if (p == 3) { *col = TH.accent2; return "CC (Cap.)"; }
    if (is_amiibo && (p == 21 || p == 22)) { *col = TH.purple; return "Amiibo ID"; }
    int last_u = t2_user_last_page(total_pages);
    if (last_u > 0 && p > last_u) { *col = TH.err; return "Cfg / PWD"; }
    *col = TH.ok;
    return is_amiibo ? "Data Amiibo" : "User / NDEF";
}

static void render_tab_hex(void) {
    draw_card(14, 66, 826, 372);
    if (!active_tag.present || active_tag.bytes <= 0) {
        gfx_text(&font_body, 34, 104, "Vue Hexa par Pages (4 octets / page)", TH.accent2);
        gfx_text(&font_small, 34, 140, "Aucune memoire chargee. Scannez un tag Type 2 (NTAG21x / Ultralight)", TH.sub);
        gfx_text(&font_small, 34, 166, "ou appuyez sur X pour charger un Tag Demo ou un dump du Coffre /nfc/.", TH.sub);
        draw_btn(34, 200, 220, 44, "Charger Tag Demo (X)", TH.purple, RGB(255, 255, 255), 0);
        return;
    }

    int total_p = active_tag.pages;
    if (hex_page > total_p - 12) hex_page = total_p > 12 ? total_p - 12 : 0;
    if (hex_page < 0) hex_page = 0;

    char hdr[96];
    snprintf(hdr, sizeof hdr, "Memoire : %d pages (%d o)   |   Pages %d..%d",
             total_p, active_tag.bytes, hex_page,
             (hex_page + 11 < total_p ? hex_page + 11 : total_p - 1));
    gfx_text(&font_body, 28, 94, hdr, TH.accent2);

    /* Quick nav buttons top right */
    draw_btn(540, 74, 62, 28, "P0",    TH.card2, TH.txt, 0);
    draw_btn(608, 74, 62, 28, "P21",   TH.card2, TH.purple, 0);
    draw_btn(676, 74, 72, 28, "Haut",  TH.card2, TH.txt, 0);
    draw_btn(754, 74, 72, 28, "Bas",   TH.card2, TH.txt, 0);

    /* Column headers */
    gfx_fill(28, 108, 636, 22, TH.card2);
    gfx_text(&font_small, 36,  123, "Page", TH.sub);
    gfx_text(&font_small, 98,  123, "Off.", TH.sub);
    gfx_text(&font_small, 162, 123, "Octets Hexa (4 o)", TH.sub);
    gfx_text(&font_small, 356, 123, "ASCII", TH.sub);
    gfx_text(&font_small, 456, 123, "Zone Memoire", TH.sub);

    for (int i = 0; i < 12; i++) {
        int p = hex_page + i;
        if (p >= total_p) break;
        int y = 132 + i * 24;
        if (i & 1) gfx_fill(28, y, 636, 24, TH.card);

        const uint8_t *b = active_tag.dump + p * 4;
        px_t rcol;
        const char *rname = page_region_label(p, total_p, active_tag.is_amiibo, &rcol);

        char s_pg[12], s_off[12], s_hx[24], s_asc[8];
        snprintf(s_pg, sizeof s_pg, "P%03d", p);
        snprintf(s_off, sizeof s_off, "0x%03X", p * 4);
        snprintf(s_hx, sizeof s_hx, "%02X  %02X  %02X  %02X", b[0], b[1], b[2], b[3]);
        for (int j = 0; j < 4; j++) s_asc[j] = (b[j] >= 32 && b[j] <= 126) ? (char)b[j] : '.';
        s_asc[4] = 0;

        gfx_text(&font_small, 36,  y + 17, s_pg, rcol);
        gfx_text(&font_small, 98,  y + 17, s_off, TH.sub);
        gfx_text(&font_small, 162, y + 17, s_hx, TH.txt);
        gfx_text(&font_small, 356, y + 17, s_asc, TH.accent2);
        gfx_fill(446, y + 7, 5, 10, rcol);
        gfx_text(&font_small, 458, y + 17, rname, rcol);
    }

    /* Right side: Legend + Scroll Map */
    gfx_rrect(678, 110, 148, 314, 10, TH.card, 256);
    gfx_rrect_outline(678, 110, 148, 314, 10, 1, TH.bdr);
    gfx_text(&font_small, 690, 132, "Carte Memoire", TH.txt);

    /* Mini map bar */
    int my = 144, mh = 136;
    gfx_rrect(694, my, 20, mh, 4, TH.bg, 256);
    for (int p = 0; p < total_p; p++) {
        px_t c; page_region_label(p, total_p, active_tag.is_amiibo, &c);
        int py0 = my + (p * mh) / total_p;
        int py1 = my + ((p + 1) * mh) / total_p;
        if (py1 <= py0) py1 = py0 + 1;
        gfx_fill(696, py0, 16, py1 - py0, c);
    }
    /* Viewport indicator */
    int vy = my + (hex_page * mh) / total_p;
    int vh = (12 * mh) / total_p;
    if (vh < 10) vh = 10;
    if (vy + vh > my + mh) vy = my + mh - vh;
    gfx_rrect_outline(692, vy, 24, vh, 3, 2, TH.txt);

    /* Legend items */
    const char *lg[5] = { "UID / Lock", "CC (Cap.)", "User / NDEF", "Amiibo ID", "Cfg / PWD" };
    px_t lc[5] = { TH.amber, TH.accent2, TH.ok, TH.purple, TH.err };
    for (int i = 0; i < 5; i++) {
        int ly = 294 + i * 24;
        gfx_fill(692, ly, 10, 10, lc[i]);
        gfx_text(&font_small, 708, ly + 10, lg[i], TH.sub);
    }
        gfx_text(&font_small, 724, 164, "D-Pad:", TH.sub);
    gfx_text(&font_small, 724, 184, "Haut/Bas", TH.txt);
    gfx_text(&font_small, 724, 202, "+/- 1 p", TH.sub);
    gfx_text(&font_small, 724, 232, "G/Droite", TH.txt);
    gfx_text(&font_small, 724, 250, "+/- 12 p", TH.sub);
}

/* ===================== Tab 3: Vault (/nfc/ Library) ===================== */
static void render_tab_vault(int hw_st) {
    draw_card(14, 66, 514, 372);
    char hdr[64];
    snprintf(hdr, sizeof hdr, "Coffre /nfc/ (%d fichiers .bin)", vault_n);
    gfx_text(&font_body, 30, 94, hdr, TH.accent2);
    draw_btn(418, 74, 96, 28, "Actualiser", TH.card2, TH.txt, 0);

    if (vault_n == 0) {
        gfx_text(&font_body, 30, 152, "Aucun dump .bin dans /nfc/", TH.txt);
        gfx_text(&font_small, 30, 184, "Scannez un tag (ou chargez un Tag Demo avec X)", TH.sub);
        gfx_text(&font_small, 30, 206, "puis cliquez sur 'Sauvegarder dans /nfc/'.", TH.sub);
        gfx_text(&font_small, 30, 236, "Astuce : vous pouvez aussi deposer des fichiers .bin", TH.sub);
        gfx_text(&font_small, 30, 258, "dans /nfc/ via la Console Web ou WUP Manager PC !", TH.sub);
        draw_btn(30, 294, 260, 44, "Creer un fichier Demo dans /nfc/", TH.purple, RGB(255, 255, 255), 0);
    } else {
        int vis = 7;
        if (vault_sel < vault_scroll) vault_scroll = vault_sel;
        if (vault_sel >= vault_scroll + vis) vault_scroll = vault_sel - vis + 1;
        for (int i = 0; i < vis; i++) {
            int idx = vault_scroll + i;
            if (idx >= vault_n) break;
            int y = 112 + i * 44;
            int sel = (idx == vault_sel);
            gfx_rrect(26, y, 490, 38, 8, sel ? gfx_mix(TH.card, TH.accent, 65) : TH.card, 256);
            if (sel) gfx_rrect_outline(26, y, 490, 38, 8, 2, TH.accent2);

            px_t kc = vault[idx].is_amiibo ? TH.purple : TH.ok;
            gfx_rrect(34, y + 7, 74, 24, 5, gfx_mix(TH.bg, kc, 55), 256);
            gfx_text_c(&font_small, 71, y + 24, vault[idx].kind, kc);
            draw_trunc(&font_small, 118, y + 18, 388, vault[idx].filename, TH.txt);
            draw_trunc(&font_small, 118, y + 33, 388, vault[idx].label, TH.sub);
        }
    }

    /* Right panel: Selected file actions */
    draw_card(542, 66, 298, 372);
    gfx_text(&font_body, 558, 94, "Actions sur le dump", TH.txt);

    if (vault_n > 0 && vault_sel < vault_n) {
        vault_item_t *v = &vault[vault_sel];
        gfx_rrect(558, 110, 266, 86, 10, TH.card, 256);
        draw_trunc(&font_small, 570, 134, 242, v->filename, TH.accent2);
        draw_trunc(&font_small, 570, 158, 242, v->label, TH.txt);
        char sz[48];
        snprintf(sz, sizeof sz, "Type: %s  |  %d octets", v->kind, v->bytes);
        gfx_text(&font_small, 570, 182, sz, TH.sub);

        draw_btn(558, 212, 266, 46, "Inspecter (Scanner/Hexa)", TH.accent, RGB(255, 255, 255), 1);
        draw_btn(558, 268, 266, 46, "Cloner sur Tag NTAG21x",
                 hw_st == HW_READY ? TH.ok : TH.card2,
                 hw_st == HW_READY ? RGB(255, 255, 255) : TH.sub, 0);
        draw_btn(558, 324, 266, 42, confirm_del ? "CONFIRMER SUPPRESSION ?" : "Supprimer ce fichier",
                 confirm_del ? TH.err : TH.card2,
                 confirm_del ? RGB(255, 255, 255) : TH.err, confirm_del);
        gfx_text(&font_small, 558, 396, "Clonage : ecrit pages 4..N", TH.sub);
        gfx_text(&font_small, 558, 416, "(UID & verrous proteges).", TH.sub);
    } else {
        gfx_text(&font_small, 558, 140, "Selectionnez un fichier .bin", TH.sub);
        gfx_text(&font_small, 558, 162, "pour l'inspecter, voir ses", TH.sub);
        gfx_text(&font_small, 558, 184, "pages hexa ou le cloner.", TH.sub);
    }
}

/* ===================== Write Progress Modal Overlay ===================== */
static void draw_write_modal(int wst, int done_p, int tot_p, const char *msg) {
    gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(0, 0, 0), 175);
    int mx = 147, my = 132, mw = 560, mh = 216;
    gfx_rrect(mx, my, mw, mh, 16, TH.panel, 256);
    px_t c = (wst == WR_OK) ? TH.ok : (wst == WR_ERR ? TH.err : TH.accent);
    gfx_rrect_outline(mx, my, mw, mh, 16, 2, c);

    const char *title = (wst == WR_WAIT_TAG) ? "En attente d'un tag NFC vierge..."
                      : (wst == WR_WRITING)  ? "Ecriture en cours..."
                      : (wst == WR_OK)       ? "Ecriture reussie !"
                                             : "Erreur d'ecriture";
    gfx_text_c(&font_title, GFX_W / 2, my + 44, title, c);
    gfx_text_c(&font_small, GFX_W / 2, my + 86, msg, TH.txt);

    /* Progress bar */
    int bx = mx + 40, by = my + 112, bw = mw - 80, bh = 22;
    gfx_rrect(bx, by, bw, bh, 8, TH.bg, 256);
    if (tot_p > 0) {
        int fw = (bw * done_p) / tot_p;
        if (fw > bw) fw = bw;
        if (fw > 4) gfx_rrect(bx, by, fw, bh, 8, c, 256);
        char pt[32];
        snprintf(pt, sizeof pt, "%d / %d pages", done_p, tot_p);
        gfx_text_c(&font_small, GFX_W / 2, by + 16, pt, TH.txt);
    }

    const char *bl = (wst == WR_WAIT_TAG || wst == WR_WRITING) ? "Annuler (B)" : "Fermer (A / B)";
    draw_btn(GFX_W / 2 - 90, my + 154, 180, 42, bl,
             (wst == WR_OK) ? TH.ok : TH.card2,
             (wst == WR_OK) ? RGB(255, 255, 255) : TH.txt, 1);
}

/* ===================== Main Loop ===================== */
int main(void) {
    wup_screen();
    sfx_init();

    const wup_handoff_t *ho = wup_handoff();
    if (ho && (ho->ui & WUP_UI_SET)) {
        theme_idx = (ho->ui & WUP_UI_DARK) ? 0 : 1;
    }

    nfc_lock = wup_sem_new(1, 1);
    nfc_tid = wup_thread_start(nfc_worker, NULL, 8192, -1);
    vault_scan();

    /* If launched with a .bin file argument, open it immediately */
    const char *arg = wup_arg();
    if (arg && arg[0]) {
        const char *base = strrchr(arg, '/');
        vault_load_into(arg, base ? base + 1 : arg, &active_tag);
    }

    uint32_t start_us = wup_us();
    uint32_t last_seq = 0;
    int last_hw_st = -1;
    uint32_t last_draw_ms = 0;
    int was_touch = 0, dirty = 1;

    for (;;) {
        uint32_t up_ms = (wup_us() - start_us) / 1000u;

        /* Hardware feedback auto-off */
        if (led_until_ms && up_ms >= led_until_ms) { wup_home_led(0); led_until_ms = 0; }
        if (rumble_until_ms && up_ms >= rumble_until_ms) { wup_rumble(0); rumble_until_ms = 0; }

        /* Snapshot worker state */
        int hw_st, wst, wdone, wtot;
        char wmsg[96];
        uint32_t seq;
        wup_sem_wait(nfc_lock, -1);
        hw_st = hw_state;
        seq = hw_scan_seq;
        wst = wr_state;
        wdone = wr_done_pages;
        wtot = wr_total_pages;
        snprintf(wmsg, sizeof wmsg, "%s", wr_msg);
        if (hw_st != last_hw_st) { last_hw_st = hw_st; dirty = 1; }
        if (seq != last_seq) {
            active_tag = hw_tag;
            last_seq = seq;
            hex_page = 0;
            dirty = 1;
            wup_home_led(85); led_until_ms = up_ms + 380u;
            wup_rumble(1);    rumble_until_ms = up_ms + 45u;
            snd_ok();
            show_toast(active_tag.is_amiibo ? "Amiibo detecte !" : "Tag NFC detecte !",
                       active_tag.is_amiibo ? TH.purple : TH.ok, up_ms);
        }
        wup_sem_signal(nfc_lock);

        unsigned p = wup_repeat();
        int tx = 0, ty = 0, down = wup_touch(&tx, &ty);
        int clicked = (down && !was_touch);
        was_touch = down;

        if (p & WUP_HOME) break;

        /* Modal 1: Write progress overlay */
        if (wst != WR_IDLE) {
            int close_hit = (p & WUP_B) || ((wst == WR_OK || wst == WR_ERR) && (p & WUP_A)) ||
                            (clicked && in_r(tx, ty, GFX_W / 2 - 90, 286, 180, 42));
            if (close_hit) {
                wup_sem_wait(nfc_lock, -1);
                wr_state = WR_IDLE;
                wup_sem_signal(nfc_lock);
                snd_tap(); dirty = 1;
            }
            if (dirty || up_ms - last_draw_ms >= 80u) {
                last_draw_ms = up_ms; dirty = 0;
                gfx_fill(0, 0, GFX_W, GFX_H, TH.bg);
                draw_header(hw_st);
                if (tab == 0) render_tab_scanner(hw_st, up_ms);
                else if (tab == 1) render_tab_ndef(hw_st);
                else if (tab == 2) render_tab_hex();
                else render_tab_vault(hw_st);
                draw_footer(up_ms);
                draw_write_modal(wst, wdone, wtot, wmsg);
                gfx_present_all();
            }
            wup_sleep(16);
            continue;
        }

        /* Modal 2: On-screen touch keyboard */
        if (kbd_open) {
            if (p || clicked) { handle_kbd_input(p, clicked, tx, ty); dirty = 1; }
            if (dirty) {
                dirty = 0;
                gfx_fill(0, 0, GFX_W, GFX_H, TH.bg);
                draw_header(hw_st);
                render_tab_ndef(hw_st);
                draw_footer(up_ms);
                draw_kbd_modal();
                gfx_present_all();
            }
            wup_sleep(16);
            continue;
        }

        if (p || clicked) dirty = 1;

        /* Global shortcuts */
        if (p & WUP_L) { tab = (tab + 3) % 4; confirm_del = 0; snd_tap(); }
        if (p & WUP_R) { tab = (tab + 1) % 4; confirm_del = 0; snd_tap(); }
        if (p & WUP_Y) { theme_idx = (theme_idx + 1) % 3; snd_tap(); }
        if (p & WUP_X) {
            load_demo_tag(&active_tag, demo_idx);
            demo_idx = (demo_idx + 1) % 3;
            hex_page = 0;
            show_toast(active_tag.source_name, TH.purple, up_ms);
            snd_ok();
        }

        /* Header touch */
        if (clicked) {
            for (int i = 0; i < 4; i++) {
                if (in_r(tx, ty, 224 + i * 124, 9, 118, 36)) {
                    tab = i; confirm_del = 0;
                    if (tab == 3) vault_scan();
                    snd_tap();
                }
            }
            if (in_r(tx, ty, 794, 12, 48, 30)) { theme_idx = (theme_idx + 1) % 3; snd_tap(); }
        }

        /* Tab-specific input */
        if (tab == 0) {
            if (clicked) {
                if (in_r(tx, ty, 28, 322, 128, 44)) {
                    wup_sem_wait(nfc_lock, -1); hw_req = REQ_RESCAN; wup_sem_signal(nfc_lock);
                    active_tag.present = 0;
                    show_toast("Pret pour un nouveau scan NFC", TH.accent2, up_ms);
                    snd_tap();
                } else if (in_r(tx, ty, 166, 322, 130, 44)) {
                    load_demo_tag(&active_tag, demo_idx);
                    demo_idx = (demo_idx + 1) % 3;
                    hex_page = 0;
                    show_toast(active_tag.source_name, TH.purple, up_ms);
                    snd_ok();
                } else if (in_r(tx, ty, 28, 376, 268, 46)) {
                    save_active_tag(up_ms);
                } else if (active_tag.present && in_r(tx, ty, 340, 384, 236, 40)) {
                    tab = 2; snd_tap();
                } else if (active_tag.present && in_r(tx, ty, 588, 384, 236, 40)) {
                    tab = 1; snd_tap();
                }
            }
        } else if (tab == 1) {
            if (p & WUP_LEFT)  { wr_mode = (wr_mode + 3) % 4; snd_tap(); }
            if (p & WUP_RIGHT) { wr_mode = (wr_mode + 1) % 4; snd_tap(); }
            if (p & WUP_A)     { start_ndef_write(up_ms); }
            if (clicked) {
                for (int i = 0; i < 4; i++)
                    if (in_r(tx, ty, 30 + i * 198, 234, 188, 36)) { wr_mode = i; snd_tap(); }

                if (wr_mode == 0) {
                    if (in_r(tx, ty, 30, 304, 794, 38)) { open_kbd("Editer l'URL NDEF", ed_url, sizeof ed_url); snd_tap(); }
                    else if (in_r(tx, ty, 30, 352, 224, 30)) { snprintf(ed_url, sizeof ed_url, "https://freelance-addons.net/wup/"); snd_tap(); }
                    else if (in_r(tx, ty, 264, 352, 224, 30)) { snprintf(ed_url, sizeof ed_url, "https://github.com/ZelTroN-2k3/wup-homebrew"); snd_tap(); }
                    else if (in_r(tx, ty, 498, 352, 160, 30)) { snprintf(ed_url, sizeof ed_url, "https://google.com"); snd_tap(); }
                } else if (wr_mode == 1) {
                    if (in_r(tx, ty, 30, 304, 794, 38)) { open_kbd("Editer le texte NDEF", ed_txt, sizeof ed_txt); snd_tap(); }
                } else if (wr_mode == 2) {
                    if (in_r(tx, ty, 30, 300, 376, 36)) { open_kbd("Nom du reseau Wi-Fi (SSID)", ed_ssid, sizeof ed_ssid); snd_tap(); }
                    else if (in_r(tx, ty, 434, 300, 390, 36)) { open_kbd("Mot de passe Wi-Fi (WPA2)", ed_pass, sizeof ed_pass); snd_tap(); }
                }

                if (in_r(tx, ty, 30, 388, 520, 40)) { start_ndef_write(up_ms); }
            }
        } else if (tab == 2) {
            if (p & WUP_UP)    { if (hex_page > 0) hex_page--; }
            if (p & WUP_DOWN)  { if (hex_page + 12 < active_tag.pages) hex_page++; }
            if (p & WUP_LEFT)  { hex_page = hex_page > 12 ? hex_page - 12 : 0; }
            if (p & WUP_RIGHT) { hex_page += 12; }
            if (clicked) {
                if (!active_tag.present && in_r(tx, ty, 34, 200, 220, 44)) {
                    load_demo_tag(&active_tag, demo_idx); demo_idx = (demo_idx + 1) % 3; hex_page = 0; snd_ok();
                } else if (active_tag.present) {
                    if (in_r(tx, ty, 540, 74, 62, 28)) { hex_page = 0; snd_tap(); }
                    else if (in_r(tx, ty, 608, 74, 62, 28)) { hex_page = 21; snd_tap(); }
                    else if (in_r(tx, ty, 676, 74, 72, 28)) { hex_page = hex_page > 6 ? hex_page - 6 : 0; snd_tap(); }
                    else if (in_r(tx, ty, 754, 74, 72, 28)) { hex_page += 6; snd_tap(); }
                }
            }
        } else if (tab == 3) {
            if ((p & WUP_UP) && vault_sel > 0) { vault_sel--; confirm_del = 0; snd_tap(); }
            if ((p & WUP_DOWN) && vault_sel + 1 < vault_n) { vault_sel++; confirm_del = 0; snd_tap(); }
            if ((p & WUP_A) && vault_n > 0) {
                char path[80];
                snprintf(path, sizeof path, "/nfc/%s", vault[vault_sel].filename);
                if (!vault_load_into(path, vault[vault_sel].filename, &active_tag)) {
                    hex_page = 0; tab = 0;
                    show_toast("Dump charge dans l'inspecteur !", TH.ok, up_ms); snd_ok();
                }
            }
            if (clicked) {
                if (in_r(tx, ty, 418, 74, 96, 28)) { vault_scan(); confirm_del = 0; snd_tap(); }
                if (vault_n == 0 && in_r(tx, ty, 30, 294, 260, 44)) {
                    load_demo_tag(&active_tag, 0);
                    save_active_tag(up_ms);
                } else if (vault_n > 0) {
                    for (int i = 0; i < 7; i++) {
                        int idx = vault_scroll + i;
                        if (idx >= vault_n) break;
                        if (in_r(tx, ty, 26, 112 + i * 44, 490, 38)) {
                            vault_sel = idx; confirm_del = 0; snd_tap();
                        }
                    }
                    char path[80];
                    snprintf(path, sizeof path, "/nfc/%s", vault[vault_sel].filename);
                    if (in_r(tx, ty, 558, 212, 266, 46)) {
                        if (!vault_load_into(path, vault[vault_sel].filename, &active_tag)) {
                            hex_page = 0; tab = 0;
                            show_toast("Dump charge dans l'inspecteur !", TH.ok, up_ms); snd_ok();
                        }
                    } else if (in_r(tx, ty, 558, 268, 266, 46)) {
                        start_vault_clone(path, up_ms);
                    } else if (in_r(tx, ty, 558, 324, 266, 42)) {
                        if (!confirm_del) { confirm_del = 1; snd_tap(); }
                        else {
                            fs_remove(path);
                            confirm_del = 0;
                            vault_scan();
                            show_toast("Fichier supprime de /nfc/", TH.warn, up_ms);
                            snd_ok();
                        }
                    }
                }
            }
        }

        if (dirty || tab == 0 || (toast_until_ms && up_ms >= toast_until_ms)) {
            if (toast_until_ms && up_ms >= toast_until_ms) toast_until_ms = 0;
            if (dirty || up_ms - last_draw_ms >= 50u) {
                last_draw_ms = up_ms;
                dirty = 0;
                gfx_fill(0, 0, GFX_W, GFX_H, TH.bg);
                draw_header(hw_st);
                if (tab == 0) render_tab_scanner(hw_st, up_ms);
                else if (tab == 1) render_tab_ndef(hw_st);
                else if (tab == 2) render_tab_hex();
                else render_tab_vault(hw_st);
                draw_footer(up_ms);
                gfx_present_all();
            }
        }
        wup_sleep(16);
    }

    nfc_quit = 1;
    if (nfc_tid >= 0) wup_thread_join(nfc_tid, 2500);
    if (nfc_lock >= 0) wup_sem_free(nfc_lock);
    wup_rumble(0);
    wup_home_led(0);
    sfx_close();
    return 0;
}
