/* fbx_hid.h — Protocole natif officiel Freebox Player (RUDP + FOILS HID sur UDP) + mDNS _hid._udp.local
 * Aligné 100 % sur fbx/foils_hid (test/remote.c & test/mapping.c) pour Freebox Delta / Devialet & Revolution. */
#pragma once
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/socket.h>
#include <poll.h>
#include <arpa/inet.h>

/* Commandes RUDP */
#define RUDP_CMD_NOOP     0
#define RUDP_CMD_CLOSE    1
#define RUDP_CMD_CONN_REQ 2
#define RUDP_CMD_CONN_RSP 3
#define RUDP_CMD_PING     4
#define RUDP_CMD_PONG     5
#define RUDP_CMD_APP      0x10

#define RUDP_OPT_RELIABLE 1
#define RUDP_OPT_ACK      2

/* Commandes FOILS HID */
#define FOILS_HID_DEVICE_NEW     0
#define FOILS_HID_DEVICE_DROPPED 1
#define FOILS_HID_DEVICE_OPEN    2
#define FOILS_HID_DEVICE_CLOSE   3
#define FOILS_HID_FEATURE        4
#define FOILS_HID_DATA           5
#define FOILS_HID_GRAB           6
#define FOILS_HID_RELEASE        7

/* Report IDs HID Freebox */
#define HID_REP_UNICODE  1
#define HID_REP_KEYBOARD 2
#define HID_REP_CONSUMER 3
#define HID_REP_DESKTOP  4

/* Descripteur HID officiel Freebox (fbx/foils_hid test/remote.c — max Consumer 0x0FB0 pour Netflix/TV/YouTube) */
static const uint8_t FBX_HID_DESC[] = {
    0x05, 0x01, 0x09, 0x06,
    0xA1, 0x01, 0x85, 0x01, 0x05, 0x10, 0x08, 0x95, 0x01, 0x75, 0x20,
    0x14, 0x27, 0xFF, 0xFF, 0xFF, 0x81, 0x62, 0xC0,
    0xA1, 0x01, 0x85, 0x02, 0x95, 0x01, 0x75, 0x08, 0x15, 0x00, 0x26, 0xFF, 0x00,
    0x05, 0x07, 0x19, 0x00, 0x2A, 0xFF, 0x00, 0x80, 0xC0,
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x95, 0x01, 0x75, 0x10,
    0x19, 0x00, 0x2A, 0xB0, 0x0F, 0x15, 0x00, 0x26, 0xB0, 0x0F, 0x80, 0xC0,
    0x05, 0x01, 0x0A, 0x80, 0x00, 0xA1, 0x01, 0x85, 0x04, 0x75, 0x01, 0x95, 0x04,
    0x1A, 0x81, 0x00, 0x2A, 0x84, 0x00, 0x81, 0x02, 0x75, 0x01, 0x95, 0x04,
    0x81, 0x01, 0xC0
};

typedef struct {
    const char *name;
    uint8_t  report_id; /* 1=Unicode (32b), 2=Keyboard (8b), 3=Consumer (16b), 4=Desktop (8b) */
    uint16_t code;
} fbx_hid_key_t;

/* Table officielle Freebox Delta / Devialet (fbx/foils_hid/test/mapping.c) */
static const fbx_hid_key_t FBX_HID_KEYS[] = {
    { "power",    HID_REP_KEYBOARD, 0x0066 }, /* HID_KEYBOARD_POWER (Power/kbd) */
    { "home",     HID_REP_CONSUMER, 0x018F }, /* Touche free (Home Screen) */
    { "red",      HID_REP_CONSUMER, 0x0204 }, /* Retour / Sortie (AC Exit) */
    { "back",     HID_REP_CONSUMER, 0x0204 },
    { "blue",     HID_REP_CONSUMER, 0x0221 }, /* Recherche (AC Search) */
    { "green",    HID_REP_CONSUMER, 0x0040 }, /* Menu */
    { "yellow",   HID_REP_CONSUMER, 0x0209 }, /* Info (i / AC Properties) */
    { "info",     HID_REP_CONSUMER, 0x0209 },
    { "epg",      HID_REP_CONSUMER, 0x0F04 }, /* Guide / WhatsOn Freebox */
    { "up",       HID_REP_KEYBOARD, 0x0052 },
    { "down",     HID_REP_KEYBOARD, 0x0051 },
    { "left",     HID_REP_KEYBOARD, 0x0050 },
    { "right",    HID_REP_KEYBOARD, 0x004F },
    { "ok",       HID_REP_KEYBOARD, 0x0028 }, /* Enter */
    { "vol_inc",  HID_REP_CONSUMER, 0x00E9 },
    { "vol_dec",  HID_REP_CONSUMER, 0x00EA },
    { "mute",     HID_REP_CONSUMER, 0x00E2 },
    { "prgm_inc", HID_REP_CONSUMER, 0x009C },
    { "prgm_dec", HID_REP_CONSUMER, 0x009D },
    { "rec",      HID_REP_CONSUMER, 0x00B2 },
    { "play",     HID_REP_CONSUMER, 0x00CD }, /* Play/Pause */
    { "stop",     HID_REP_CONSUMER, 0x00B7 },
    { "bwd",      HID_REP_CONSUMER, 0x00B4 }, /* Rewind << */
    { "fwd",      HID_REP_CONSUMER, 0x00B3 }, /* Fast Forward >> */
    { "prev",     HID_REP_CONSUMER, 0x00B6 }, /* |< */
    { "next",     HID_REP_CONSUMER, 0x00B5 }, /* >| */
    { "netflix",  HID_REP_CONSUMER, 0x0F0B }, /* Freebox App Netflix */
    { "tv",       HID_REP_CONSUMER, 0x0F01 }, /* Freebox App TV */
    { "replay",   HID_REP_CONSUMER, 0x0F02 }, /* Freebox App Replay */
    { "youtube",  HID_REP_CONSUMER, 0x0F07 }, /* Freebox App YouTube */
    { "pip",      HID_REP_CONSUMER, 0x0F0A }, /* Freebox App PiP */
    { "media",    HID_REP_CONSUMER, 0x0F06 }, /* Freebox App Media */
    { "swap",     HID_REP_KEYBOARD, 0x002A }, /* Backspace */
    { "list",     HID_REP_CONSUMER, 0x0F05 }, /* Enregistrements */
    { "options",  HID_REP_DESKTOP,  0x0008 }, /* Context Menu */
    { "audio",    HID_REP_CONSUMER, 0x0173 }, /* Piste audio */
    { "sub",      HID_REP_CONSUMER, 0x0175 }, /* Sous-titres */
    { "mail",     HID_REP_CONSUMER, 0x0171 }, /* Piste video */
    { "help",     HID_REP_CONSUMER, 0x0060 }, /* Debug flux */
    { "0",        HID_REP_UNICODE,  '0'    },
    { "1",        HID_REP_UNICODE,  '1'    },
    { "2",        HID_REP_UNICODE,  '2'    },
    { "3",        HID_REP_UNICODE,  '3'    },
    { "4",        HID_REP_UNICODE,  '4'    },
    { "5",        HID_REP_UNICODE,  '5'    },
    { "6",        HID_REP_UNICODE,  '6'    },
    { "7",        HID_REP_UNICODE,  '7'    },
    { "8",        HID_REP_UNICODE,  '8'    },
    { "9",        HID_REP_UNICODE,  '9'    },
};

static const fbx_hid_key_t *fbx_hid_lookup(const char *name) {
    if (!name) return NULL;
    for (unsigned i = 0; i < sizeof FBX_HID_KEYS / sizeof FBX_HID_KEYS[0]; i++)
        if (strcmp(FBX_HID_KEYS[i].name, name) == 0) return &FBX_HID_KEYS[i];
    return NULL;
}

static inline void put_be16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static inline void put_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static inline uint16_t get_be16(const uint8_t *p) { return (uint16_t)(((uint16_t)p[0] << 8) | p[1]); }

typedef struct {
    int fd;
    struct sockaddr_in peer;
    int connected;
    uint16_t out_seq;
    uint16_t out_unrel;
    uint16_t in_seq;
    uint16_t last_ack;
    uint8_t  grabbed_mask;
    uint32_t last_tx_ms;
} fbx_hid_t;

static void fbx_hid_init(fbx_hid_t *h) {
    memset(h, 0, sizeof *h);
    h->fd = -1;
}

static void fbx_hid_close(fbx_hid_t *h) {
    if (h->fd >= 0) {
        if (h->connected) {
            uint8_t pkt[8];
            pkt[0] = RUDP_CMD_CLOSE;
            pkt[1] = RUDP_OPT_RELIABLE | RUDP_OPT_ACK;
            put_be16(pkt + 2, h->in_seq);
            put_be16(pkt + 4, ++h->out_seq);
            put_be16(pkt + 6, 0);
            sendto(h->fd, pkt, 8, 0, (struct sockaddr *)&h->peer, sizeof h->peer);
        }
        close(h->fd);
        h->fd = -1;
    }
    h->connected = 0;
    h->grabbed_mask = 0;
}

/* Traite tous les paquets entrants (ACK / PING->PONG / GRAB), en laissant follow_ms entre paquets */
static void fbx_hid_drain(fbx_hid_t *h, int first_ms, int follow_ms) {
    if (h->fd < 0) return;
    struct pollfd pf = { .fd = h->fd, .events = POLLIN };
    int tmo = first_ms;
    while (poll(&pf, 1, tmo) > 0) {
        tmo = follow_ms;
        uint8_t rx[256];
        int n = (int)recvfrom(h->fd, rx, sizeof rx, 0, NULL, NULL);
        if (n < 8) break;
        uint8_t cmd = rx[0], opt = rx[1];
        uint16_t ack = get_be16(rx + 2);
        uint16_t rel = get_be16(rx + 4);
        if (opt & RUDP_OPT_ACK) h->last_ack = ack;

        if (cmd == RUDP_CMD_APP + FOILS_HID_GRAB && n >= 16) {
            uint32_t rep = ((uint32_t)rx[12] << 24) | ((uint32_t)rx[13] << 16) | ((uint32_t)rx[14] << 8) | rx[15];
            if (rep < 8) h->grabbed_mask |= (uint8_t)(1u << rep);
        }

        if (opt & RUDP_OPT_RELIABLE) {
            h->in_seq = rel;
            if (cmd == RUDP_CMD_PING) {
                uint8_t pong[32];
                int plen = n > 32 ? 32 : n;
                memcpy(pong, rx, (size_t)plen);
                pong[0] = RUDP_CMD_PONG;
                pong[1] = RUDP_OPT_ACK;
                put_be16(pong + 2, h->in_seq);
                put_be16(pong + 4, h->out_seq);
                put_be16(pong + 6, ++h->out_unrel);
                sendto(h->fd, pong, (size_t)plen, 0, (struct sockaddr *)&h->peer, sizeof h->peer);
            } else {
                uint8_t ackp[8];
                ackp[0] = RUDP_CMD_NOOP;
                ackp[1] = RUDP_OPT_ACK;
                put_be16(ackp + 2, h->in_seq);
                put_be16(ackp + 4, h->out_seq);
                put_be16(ackp + 6, ++h->out_unrel);
                sendto(h->fd, ackp, 8, 0, (struct sockaddr *)&h->peer, sizeof h->peer);
            }
        }
        if (cmd == RUDP_CMD_CLOSE) {
            h->connected = 0;
            break;
        }
    }
}

/* Connexion RUDP + enregistrement du peripherique HID virtuel "Unicode" */
static int fbx_hid_connect(fbx_hid_t *h, const char *ip, int port, uint32_t now_ms) {
    fbx_hid_close(h);
    struct in_addr ia;
    if (!ip || !inet_aton(ip, &ia)) return -1;
    if (port <= 0 || port > 65535) port = 24322;

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -2;

    h->fd = fd;
    memset(&h->peer, 0, sizeof h->peer);
    h->peer.sin_family = AF_INET;
    h->peer.sin_port = htons((uint16_t)port);
    h->peer.sin_addr = ia;
    h->out_seq = 1;
    h->out_unrel = 0;
    h->in_seq = 0;
    h->last_ack = 0;
    h->grabbed_mask = 0;

    /* 1. RUDP CONN_REQ */
    uint8_t req[12];
    req[0] = RUDP_CMD_CONN_REQ;
    req[1] = RUDP_OPT_RELIABLE;
    put_be16(req + 2, 0);
    put_be16(req + 4, h->out_seq);
    put_be16(req + 6, 0);
    put_be32(req + 8, 0);
    if (sendto(fd, req, sizeof req, 0, (struct sockaddr *)&h->peer, sizeof h->peer) < 0) {
        fbx_hid_close(h);
        return -3;
    }

    struct pollfd pf = { .fd = fd, .events = POLLIN };
    if (poll(&pf, 1, 1500) <= 0) {
        fbx_hid_close(h);
        return -4;
    }
    uint8_t rsp[64];
    int rn = (int)recvfrom(fd, rsp, sizeof rsp, 0, NULL, NULL);
    if (rn < 8 || rsp[0] != RUDP_CMD_CONN_RSP) {
        fbx_hid_close(h);
        return -5;
    }
    h->in_seq = get_be16(rsp + 4);
    h->last_ack = get_be16(rsp + 2);

    /* 2. FOILS_HID_DEVICE_NEW (nom officiel "Unicode") */
    uint8_t pkt[256];
    memset(pkt, 0, sizeof pkt);
    uint16_t dsz = (uint16_t)sizeof FBX_HID_DESC;
    uint16_t dpad = (uint16_t)((dsz + 3u) & ~3u);
    int off = 0;
    pkt[off++] = RUDP_CMD_APP + FOILS_HID_DEVICE_NEW;
    pkt[off++] = RUDP_OPT_RELIABLE | RUDP_OPT_ACK;
    put_be16(pkt + off, h->in_seq); off += 2;
    put_be16(pkt + off, ++h->out_seq); off += 2;
    put_be16(pkt + off, 0); off += 2;
    h->out_unrel = 0;
    put_be32(pkt + off, 0); off += 4;
    put_be32(pkt + off, 0); off += 4;
    memcpy(pkt + off, "Unicode", 7); off += 64;
    off += 32;
    put_be16(pkt + off, 0); off += 2;
    put_be16(pkt + off, 0x0100); off += 2;
    put_be16(pkt + off, 112); off += 2;
    put_be16(pkt + off, dsz); off += 2;
    put_be16(pkt + off, (uint16_t)(112 + dpad)); off += 2;
    put_be16(pkt + off, 0); off += 2;
    put_be16(pkt + off, (uint16_t)(112 + dpad)); off += 2;
    put_be16(pkt + off, 0); off += 2;
    memcpy(pkt + off, FBX_HID_DESC, dsz); off += dpad;
    off += 8;

    sendto(fd, pkt, (size_t)off, 0, (struct sockaddr *)&h->peer, sizeof h->peer);
    h->connected = 1;
    h->last_tx_ms = now_ms;

    /* Absorbe et ACK TOUS les paquets DEVICE_OPEN + GRAB 1..4 */
    fbx_hid_drain(h, 400, 80);
    return 0;
}

static void fbx_hid_send_report(fbx_hid_t *h, uint8_t rep_id, uint32_t val) {
    uint8_t pkt[24];
    int off = 0;
    pkt[off++] = RUDP_CMD_APP + FOILS_HID_DATA;
    pkt[off++] = RUDP_OPT_RELIABLE | RUDP_OPT_ACK;
    put_be16(pkt + off, h->in_seq); off += 2;
    put_be16(pkt + off, ++h->out_seq); off += 2;
    put_be16(pkt + off, 0); off += 2;
    h->out_unrel = 0;
    put_be32(pkt + off, 0); off += 4;          /* device_id = 0 */
    put_be32(pkt + off, rep_id); off += 4;     /* report_id */
    if (rep_id == HID_REP_UNICODE) {
        pkt[off++] = (uint8_t)(val & 0xFF);
        pkt[off++] = (uint8_t)((val >> 8) & 0xFF);
        pkt[off++] = (uint8_t)((val >> 16) & 0xFF);
        pkt[off++] = (uint8_t)((val >> 24) & 0xFF);
    } else if (rep_id == HID_REP_CONSUMER) {
        pkt[off++] = (uint8_t)(val & 0xFF);
        pkt[off++] = (uint8_t)((val >> 8) & 0xFF);
    } else {
        pkt[off++] = (uint8_t)(val & 0xFF);
    }
    sendto(h->fd, pkt, (size_t)off, 0, (struct sockaddr *)&h->peer, sizeof h->peer);
}

/* Envoie pression + relachement (100 ms / 600 ms long) et verifie l'ACK du Freebox Player */
static int fbx_hid_press(fbx_hid_t *h, const char *key, int long_press, uint32_t now_ms) {
    if (!h->connected || h->fd < 0) return -1;
    const fbx_hid_key_t *k = fbx_hid_lookup(key);
    if (!k) return -2;

    fbx_hid_drain(h, 0, 0);
    fbx_hid_send_report(h, k->report_id, k->code);
    fbx_hid_drain(h, long_press ? 550 : 100, 10);
    fbx_hid_send_report(h, k->report_id, 0);
    uint16_t want_ack = h->out_seq;
    h->last_tx_ms = now_ms;
    fbx_hid_drain(h, 250, 20);
    if (h->last_ack != want_ack) {
        h->connected = 0;
        return -3; /* Pas d'ACK -> session expiree, a reconnecter */
    }
    return 0;
}

static void fbx_hid_keepalive(fbx_hid_t *h, uint32_t now_ms) {
    if (!h->connected || h->fd < 0) return;
    fbx_hid_drain(h, 0, 0);
    if ((int)(now_ms - h->last_tx_ms) >= 4000) {
        uint8_t ping[16];
        ping[0] = RUDP_CMD_PING;
        ping[1] = RUDP_OPT_RELIABLE | RUDP_OPT_ACK;
        put_be16(ping + 2, h->in_seq);
        put_be16(ping + 4, ++h->out_seq);
        put_be16(ping + 6, 0);
        h->out_unrel = 0;
        put_be32(ping + 8, 0);
        put_be32(ping + 12, now_ms);
        uint16_t want = h->out_seq;
        sendto(h->fd, ping, sizeof ping, 0, (struct sockaddr *)&h->peer, sizeof h->peer);
        h->last_tx_ms = now_ms;
        fbx_hid_drain(h, 250, 20);
        if (h->last_ack != want) h->connected = 0;
    }
}

/* Decouverte automatique mDNS du Freebox Player (_hid._udp.local, QU unicast) */
static int fbx_mdns_discover(char *ip_out, size_t ip_cap, int *port_out) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;

    static const uint8_t Q[] = {
        0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        4, '_', 'h', 'i', 'd',
        4, '_', 'u', 'd', 'p',
        5, 'l', 'o', 'c', 'a', 'l',
        0x00,
        0x00, 0x0C,
        0x80, 0x01
    };
    struct sockaddr_in mcast;
    memset(&mcast, 0, sizeof mcast);
    mcast.sin_family = AF_INET;
    mcast.sin_port = htons(5353);
    inet_aton("224.0.0.251", &mcast.sin_addr);

    for (int tries = 0; tries < 2; tries++) {
        sendto(fd, Q, sizeof Q, 0, (struct sockaddr *)&mcast, sizeof mcast);
        struct pollfd pf = { .fd = fd, .events = POLLIN };
        if (poll(&pf, 1, 900) <= 0) continue;

        uint8_t rx[512];
        struct sockaddr_in from;
        socklen_t flen = sizeof from;
        int n = (int)recvfrom(fd, rx, sizeof rx, 0, (struct sockaddr *)&from, &flen);
        if (n < 24) continue;

        int found_port = 24322;
        for (int i = 12; i + 16 < n; i++) {
            if (rx[i] == 0x00 && rx[i + 1] == 0x21 && (rx[i + 2] == 0x00 || rx[i + 2] == 0x80) && rx[i + 3] == 0x01) {
                uint16_t p = get_be16(rx + i + 14);
                if (p > 1024) { found_port = p; break; }
            }
        }
        const char *s = inet_ntoa(from.sin_addr);
        if (s && s[0]) {
            snprintf(ip_out, ip_cap, "%s", s);
            if (port_out) *port_out = found_port;
            close(fd);
            return 0;
        }
    }
    close(fd);
    return -1;
}
