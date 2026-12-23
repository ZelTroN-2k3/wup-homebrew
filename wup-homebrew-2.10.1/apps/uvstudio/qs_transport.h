/* qs_transport.h — Unified transport layer for Quansheng UV-K1 / UV-K5 V3:
 *  - QST_WIFI : TCP bridge (PC uv_bridge.py or ESP32 Wi-Fi serial bridge) + UDP LAN auto-discovery
 *  - QST_UART : Direct hardware UART1 on Wii U GamePad battery-cover pads (38400 / 115200 8N1)
 *  - QST_DEMO : Built-in realistic UV-K1 F4HWN Fusion simulator for offline/emulator testing */
#pragma once
#include <stdint.h>

enum {
    QST_WIFI = 0,
    QST_UART = 1,
    QST_DEMO = 2
};

#define QST_DEFAULT_PORT      38400
#define QST_DISCOVERY_PORT    38401
#define QST_DEFAULT_BAUD      38400

typedef struct {
    int      mode;
    int      open;
    int      sock_fd;
    int      net_ready;
    uint32_t baud;
    char     host[32];
    int      port;
    char     last_err[96];
    uint32_t tx_bytes;
    uint32_t rx_bytes;
} qst_t;

void        qst_init(qst_t *t);
int         qst_open(qst_t *t, int mode, const char *host, int port, uint32_t baud);
void        qst_close(qst_t *t);
int         qst_write(qst_t *t, const uint8_t *buf, int len);
int         qst_read(qst_t *t, uint8_t *buf, int max, int timeout_ms);
void        qst_flush_rx(qst_t *t);
const char *qst_mode_label(int mode);

/* UDP LAN broadcast discovery for PC/ESP32 bridge (replies "UVBRIDGE:<port>:<label>").
 * Returns 1 if found (fills out_ip, *out_port, out_label), 0 otherwise. */
int         qst_discover_bridge(char *out_ip, int ip_cap, int *out_port, char *out_label, int lbl_cap, int timeout_ms);
