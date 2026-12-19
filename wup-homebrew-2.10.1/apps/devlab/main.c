/* Net & Sensor Lab: Boite a outils Dev-Tools pour Wii U GamePad :
 *   1. Scanner LAN Wi-Fi (/24 parallele non-bloquant, detection HTTP + hotes actifs, latence ms)
 *   2. Test Ports TCP (10 ports cles) & Ping TCP en direct avec courbe de latence
 *   3. Oscilloscope Micro 48 kHz (trigger front montant, RMS dB, frequence Hz, gain/base de temps, hold)
 *   4. Niveau a Bulle 2D de precision (degres X/Y + tarage) & Traceur Accelerometre / Gyroscope 3 axes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <arpa/inet.h>
#include "wup.h"
#include "draw2d.h"
#include "sfx.h"

WUP_APP("Net Sensor Lab");

#define C_BG     RGB(11, 14, 20)
#define C_PANEL  RGB(19, 25, 38)
#define C_CARD   RGB(28, 36, 54)
#define C_BDR    RGB(58, 70, 96)
#define C_AMBER  RGB(234, 179, 8)
#define C_CYAN   RGB(14, 165, 233)
#define C_GREEN  RGB(16, 185, 129)
#define C_RED    RGB(239, 68, 68)
#define C_BLUE   RGB(59, 130, 246)
#define C_TXT    RGB(241, 245, 249)
#define C_SUB    RGB(148, 163, 184)

static int in_r(int tx, int ty, int x, int y, int w, int h) {
    return tx >= x && tx < x + w && ty >= y && ty < y + h;
}
static void snd_tap(void) { sfx_tone(820, 960, 15, 95, 0); }

static void draw_btn(int x, int y, int w, int h, const char *lbl, px_t bg, px_t fg) {
    gfx_rrect(x, y, w, h, 9, bg, 256);
    gfx_rrect_outline(x, y, w, h, 9, 1, gfx_mix(bg, RGB(255, 255, 255), 50));
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 5, lbl, fg);
}

static void fmt_ip4(uint32_t ip_net, char *out, int cap) {
    uint8_t *b = (uint8_t *)&ip_net;
    snprintf(out, (size_t)cap, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
}

/* ==================== NETWORK WORKER (LAN SCAN & PORT PROBE) ==================== */
static int net_ok = 0;
static uint32_t my_ip = 0, my_mask = 0, my_gw = 0, my_dns = 0;

typedef struct { uint32_t ip; uint16_t ms; uint8_t http_open; } lan_host_t;
#define LAN_MAX 24
static lan_host_t lan_hosts[LAN_MAX];
static volatile int lan_count = 0, lan_prog = 0, lan_running = 0, lan_stop = 0;
static int lan_thr = -1, lan_scroll = 0;

/* TCP Port scanner & ping */
typedef struct { uint16_t port; const char *name; int state; int ms; } port_info_t; /* state: 0=idle 1=open 2=closed */
static port_info_t ports[10] = {
    { 21,    "FTP",    0, 0 },
    { 22,    "SSH",    0, 0 },
    { 23,    "Telnet", 0, 0 },
    { 53,    "DNS",    0, 0 },
    { 80,    "HTTP",   0, 0 },
    { 443,   "HTTPS",  0, 0 },
    { 445,   "SMB",    0, 0 },
    { 5000,  "Web/UP", 0, 0 },
    { 8080,  "HTTP2",  0, 0 },
    { 28802, "WUP",    0, 0 },
};
static uint32_t target_ip = 0;
static volatile int pscan_running = 0, pscan_stop = 0;
static int pscan_thr = -1;

#define PING_N 48
static int ping_hist[PING_N];
static int ping_n = 0, ping_on = 0;
static volatile int ping_running = 0, ping_stop = 0;
static int ping_thr = -1;

/* Non-blocking single TCP probe: returns 1=open, 0=refused (host alive!), -1=timeout/unreachable */
static int tcp_probe(uint32_t ip_net, uint16_t port, int timeout_ms, int *out_ms) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int nb = 1;
    ioctl(fd, FIONBIO, &nb);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = ip_net;
    uint32_t t0 = wup_us();
    int r = connect(fd, (struct sockaddr *)&sa, sizeof sa);
    int res = -1;
    if (r == 0) {
        res = 1;
    } else if (errno == EINPROGRESS || errno == EWOULDBLOCK) {
        struct pollfd pfd;
        pfd.fd = fd; pfd.events = POLLOUT; pfd.revents = 0;
        if (poll(&pfd, 1, timeout_ms) > 0) {
            int err = 0; socklen_t el = sizeof err;
            if (!getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el)) {
                if (err == 0) res = 1;
                else if (err == ECONNREFUSED) res = 0;
            }
        }
    } else if (errno == ECONNREFUSED) {
        res = 0;
    }
    if (out_ms) *out_ms = (int)((wup_us() - t0) / 1000u);
    close(fd);
    return res;
}

static void lan_worker(void *arg) {
    (void)arg;
    uint8_t base[4];
    memcpy(base, &my_ip, 4);
    lan_count = 0; lan_prog = 0;

    /* Batch 4 IPs at a time for fast ~8s /24 scan without exhausting lwIP sockets */
    for (int start = 1; start <= 254 && !lan_stop; start += 4) {
        int fds[4] = { -1, -1, -1, -1 };
        uint32_t ips[4] = { 0 }, t0s[4] = { 0 };
        struct pollfd pfds[4];
        int nf = 0;
        for (int k = 0; k < 4 && start + k <= 254; k++) {
            uint8_t ipb[4] = { base[0], base[1], base[2], (uint8_t)(start + k) };
            uint32_t ipn; memcpy(&ipn, ipb, 4);
            int fd = socket(AF_INET, SOCK_STREAM, 0);
            if (fd < 0) continue;
            int nb = 1; ioctl(fd, FIONBIO, &nb);
            struct sockaddr_in sa;
            memset(&sa, 0, sizeof sa);
            sa.sin_family = AF_INET; sa.sin_port = htons(80); sa.sin_addr.s_addr = ipn;
            t0s[nf] = wup_us();
            int r = connect(fd, (struct sockaddr *)&sa, sizeof sa);
            if (r == 0) {
                if (lan_count < LAN_MAX) {
                    lan_hosts[lan_count].ip = ipn;
                    lan_hosts[lan_count].ms = 1;
                    lan_hosts[lan_count].http_open = 1;
                    lan_count++;
                }
                close(fd);
                continue;
            }
            if (errno == EINPROGRESS || errno == EWOULDBLOCK) {
                fds[nf] = fd; ips[nf] = ipn;
                pfds[nf].fd = fd; pfds[nf].events = POLLOUT; pfds[nf].revents = 0;
                nf++;
            } else {
                close(fd);
            }
        }
        if (nf > 0) {
            uint32_t dead = wup_us() + 120000u;
            int done_mask = 0;
            while (!lan_stop && (int32_t)(dead - wup_us()) > 0 && done_mask != (1 << nf) - 1) {
                int rem = (int)((dead - wup_us()) / 1000u);
                if (rem < 5) rem = 5;
                if (poll(pfds, (nfds_t)nf, rem) <= 0) break;
                for (int i = 0; i < nf; i++) {
                    if ((done_mask & (1 << i)) || !pfds[i].revents) continue;
                    done_mask |= (1 << i);
                    int err = 0; socklen_t el = sizeof err;
                    if (!getsockopt(fds[i], SOL_SOCKET, SO_ERROR, &err, &el)) {
                        if (err == 0 || err == ECONNREFUSED) {
                            int ms = (int)((wup_us() - t0s[i]) / 1000u);
                            if (ms < 1) ms = 1;
                            if (lan_count < LAN_MAX) {
                                lan_hosts[lan_count].ip = ips[i];
                                lan_hosts[lan_count].ms = (uint16_t)ms;
                                lan_hosts[lan_count].http_open = (err == 0) ? 1 : 0;
                                lan_count++;
                            }
                        }
                    }
                    pfds[i].fd = -1;
                }
            }
            for (int i = 0; i < nf; i++) if (fds[i] >= 0) close(fds[i]);
        }
        lan_prog = start + 3 > 254 ? 254 : start + 3;
        wup_thread_sleep(5);
    }
    lan_running = 0;
}

static void pscan_worker(void *arg) {
    (void)arg;
    for (int i = 0; i < 10 && !pscan_stop; i++) {
        int ms = 0;
        int r = tcp_probe(target_ip, ports[i].port, 220, &ms);
        ports[i].state = (r == 1) ? 1 : 2;
        ports[i].ms = ms;
        wup_thread_sleep(10);
    }
    pscan_running = 0;
}

static void ping_worker(void *arg) {
    (void)arg;
    while (!ping_stop) {
        int ms = 0;
        int r = tcp_probe(target_ip, 80, 350, &ms);
        if (r < 0) r = tcp_probe(target_ip, 443, 350, &ms);
        int val = (r >= 0) ? (ms < 1 ? 1 : ms) : -1;
        if (ping_n < PING_N) ping_hist[ping_n++] = val;
        else { memmove(ping_hist, ping_hist + 1, (PING_N - 1) * sizeof ping_hist[0]); ping_hist[PING_N - 1] = val; }
        for (int k = 0; k < 20 && !ping_stop; k++) wup_thread_sleep(35);
    }
    ping_running = 0;
}

static void stop_all_net(void) {
    lan_stop = 1; pscan_stop = 1; ping_stop = 1;
    if (lan_thr >= 0)   { wup_thread_join(lan_thr, 800);   lan_thr = -1; }
    if (pscan_thr >= 0) { wup_thread_join(pscan_thr, 800); pscan_thr = -1; }
    if (ping_thr >= 0)  { wup_thread_join(ping_thr, 800);  ping_thr = -1; }
    lan_running = 0; pscan_running = 0; ping_running = 0; ping_on = 0;
}

static void start_lan_scan(void) {
    if (!net_ok || lan_running) return;
    if (lan_thr >= 0) { wup_thread_join(lan_thr, 200); lan_thr = -1; }
    lan_stop = 0; lan_running = 1; lan_scroll = 0;
    lan_thr = wup_thread_start(lan_worker, NULL, 16384, 0);
    if (lan_thr < 0) lan_running = 0;
}

static void start_port_scan(void) {
    if (!net_ok || pscan_running || !target_ip) return;
    if (pscan_thr >= 0) { wup_thread_join(pscan_thr, 200); pscan_thr = -1; }
    for (int i = 0; i < 10; i++) { ports[i].state = 0; ports[i].ms = 0; }
    pscan_stop = 0; pscan_running = 1;
    pscan_thr = wup_thread_start(pscan_worker, NULL, 12288, 0);
    if (pscan_thr < 0) pscan_running = 0;
}

static void toggle_ping(void) {
    if (!net_ok || !target_ip) return;
    if (ping_on) {
        ping_stop = 1;
        if (ping_thr >= 0) { wup_thread_join(ping_thr, 600); ping_thr = -1; }
        ping_on = 0; ping_running = 0;
    } else {
        ping_n = 0; ping_stop = 0; ping_on = 1; ping_running = 1;
        ping_thr = wup_thread_start(ping_worker, NULL, 12288, 0);
        if (ping_thr < 0) { ping_on = 0; ping_running = 0; }
    }
}

/* ==================== TAB 2: MICROPHONE OSCILLOSCOPE ==================== */
#define MIC_BUF 1024
static int16_t mic_raw[MIC_BUF], mic_disp[512];
static int mic_open_flag = 0, mic_hold = 0, mic_gain = 2, mic_tbase = 1;
static double mic_rms_db = -60.0, mic_freq_hz = 0.0;
static int mic_peak = 0;

static void mic_set(int want) {
    if (want && !mic_open_flag) {
        if (!wup_mic_open()) mic_open_flag = 1;
    } else if (!want && mic_open_flag) {
        wup_mic_close(); mic_open_flag = 0;
    }
}
static void mic_poll(void) {
    if (!mic_open_flag) return;
    int n = wup_mic_read(mic_raw, MIC_BUF);
    if (n < 64 || mic_hold) return;
    int32_t sum = 0;
    for (int i = 0; i < n; i++) sum += mic_raw[i];
    int32_t dc = sum / n;
    int64_t sq = 0;
    int pk = 0, zc = 0;
    int prev = mic_raw[0] - dc;
    for (int i = 0; i < n; i++) {
        int s = mic_raw[i] - dc;
        int a = s < 0 ? -s : s;
        if (a > pk) pk = a;
        sq += (int64_t)s * s;
        if (prev < 0 && s >= 0) zc++;
        prev = s;
    }
    mic_peak = pk;
    double rms = sqrt((double)sq / (double)n);
    mic_rms_db = rms > 1.0 ? 20.0 * log10(rms / 32768.0) : -60.0;
    mic_freq_hz = (pk > 250 && zc > 0) ? ((double)zc * 48000.0 / (double)n) : 0.0;

    /* Rising-edge trigger for steady display */
    int trig = 0;
    int limit = n - 256;
    for (int i = 1; i < limit; i++) {
        if ((mic_raw[i - 1] - dc) < 0 && (mic_raw[i] - dc) >= 0) { trig = i; break; }
    }
    for (int i = 0; i < 512; i++) {
        int idx = trig + i / (mic_tbase > 0 ? mic_tbase : 1);
        if (idx >= n) idx = n - 1;
        mic_disp[i] = (int16_t)(mic_raw[idx] - dc);
    }
}

/* ==================== TAB 3: SPIRIT LEVEL & IMU PLOTTER ==================== */
#define IMU_N 140
static float lvl_x = 0.0f, lvl_y = 0.0f, zero_x = 0.0f, zero_y = 0.0f;
static int16_t imu_hist[3][IMU_N];
static int imu_n = 0, imu_mode = 0; /* 0 = Accel, 1 = Gyro */

static void imu_poll(void) {
    wup_motion_t m; wup_motion(&m);
    /* Accelerometer tilt in degrees (smoothed IIR) */
    float ax = (float)m.accel[0], ay = (float)m.accel[1], az = (float)m.accel[2];
    float tx = (float)(atan2(ax, sqrt(ay * ay + az * az)) * (180.0 / 3.14159265));
    float ty = (float)(atan2(ay, sqrt(ax * ax + az * az)) * (180.0 / 3.14159265));
    lvl_x = lvl_x * 0.80f + tx * 0.20f;
    lvl_y = lvl_y * 0.80f + ty * 0.20f;

    int16_t s[3];
    if (imu_mode == 0) {
        s[0] = (int16_t)(m.accel[0] / 128);
        s[1] = (int16_t)(m.accel[1] / 128);
        s[2] = (int16_t)(m.accel[2] / 128);
    } else {
        s[0] = (int16_t)(m.gyro[0] / 2048);
        s[1] = (int16_t)(m.gyro[1] / 2048);
        s[2] = (int16_t)(m.gyro[2] / 2048);
    }
    if (imu_n < IMU_N) {
        for (int a = 0; a < 3; a++) imu_hist[a][imu_n] = s[a];
        imu_n++;
    } else {
        for (int a = 0; a < 3; a++) {
            memmove(imu_hist[a], imu_hist[a] + 1, (IMU_N - 1) * sizeof(int16_t));
            imu_hist[a][IMU_N - 1] = s[a];
        }
    }
}

/* ==================== RENDERING ==================== */
static int tab = 0;

static void draw_header(void) {
    gfx_fill(0, 0, GFX_W, 54, C_PANEL);
    gfx_fill(0, 53, GFX_W, 1, C_BDR);
    gfx_rrect(14, 10, 34, 34, 9, C_AMBER, 256);
    gfx_text_c(&font_body, 31, 34, ">_", RGB(15, 18, 25));
    gfx_text(&font_body, 56, 34, "Net & Sensor Lab", C_TXT);

    static const char *const tnames[4] = { "Scanner LAN", "Ports / Ping", "Oscillo Micro", "Niveau / Gyro" };
    for (int i = 0; i < 4; i++) {
        int tx = 240 + i * 130;
        int on = (tab == i);
        gfx_rrect(tx, 9, 122, 36, 10, on ? C_AMBER : C_CARD, 256);
        if (!on) gfx_rrect_outline(tx, 9, 122, 36, 10, 1, C_BDR);
        gfx_text_c(&font_small, tx + 61, 32, tnames[i], on ? RGB(15, 18, 25) : C_SUB);
    }
    gfx_text(&font_small, GFX_W - 88, 32, "L/R HOME", C_SUB);
}

static void render_lan(void) {
    /* Top network info card */
    gfx_rrect(16, 66, GFX_W - 32, 92, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 66, GFX_W - 32, 92, 14, 1, C_BDR);
    if (!net_ok) {
        gfx_text(&font_body, 32, 104, "Wi-Fi non connecte", C_RED);
        gfx_text(&font_small, 32, 132, "Connectez le GamePad dans Reglages > Reseau. Les onglets Oscillo et Niveau fonctionnent hors-ligne.", C_SUB);
        return;
    }
    char sip[24], smask[24], sgw[24], sdns[24], l1[128], l2[128];
    fmt_ip4(my_ip, sip, sizeof sip); fmt_ip4(my_mask, smask, sizeof smask);
    fmt_ip4(my_gw, sgw, sizeof sgw); fmt_ip4(my_dns, sdns, sizeof sdns);
    snprintf(l1, sizeof l1, "IP GamePad : %s   |   Masque : %s   |   RSSI : %d dBm", sip, smask, wup_wifi_rssi());
    snprintf(l2, sizeof l2, "Passerelle : %s   |   DNS : %s", sgw, sdns);
    gfx_text(&font_small, 32, 96, l1, C_CYAN);
    gfx_text(&font_small, 32, 122, l2, C_SUB);
    draw_btn(GFX_W - 186, 80, 154, 42, lan_running ? "Arreter Scan" : "Scanner le LAN", lan_running ? C_RED : C_GREEN, RGB(255, 255, 255));

    /* Progress bar */
    gfx_rrect(32, 136, GFX_W - 64, 10, 5, C_BG, 256);
    if (lan_prog > 0) {
        int pw = ((GFX_W - 64) * lan_prog) / 254;
        if (pw > 4) gfx_rrect(32, 136, pw, 10, 5, C_AMBER, 256);
    }

    /* Discovered hosts list */
    gfx_rrect(16, 170, GFX_W - 32, 296, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 170, GFX_W - 32, 296, 14, 1, C_BDR);
    char hh[96];
    snprintf(hh, sizeof hh, "Hotes detectes sur le reseau local (%d) — Touchez un hote pour tester ses ports", (int)lan_count);
    gfx_text(&font_small, 32, 196, hh, C_TXT);
    draw_btn(GFX_W - 122, 178, 42, 26, "Up", C_CARD, C_TXT);
    draw_btn(GFX_W - 74,  178, 42, 26, "Dn", C_CARD, C_TXT);

    int cnt = lan_count;
    if (cnt == 0) {
        gfx_text_c(&font_body, GFX_W / 2, 320, lan_running ? "Analyse du sous-reseau /24 en cours..." : "Cliquez sur 'Scanner le LAN' pour decouvrir vos appareils (PC, ESP32, Box...)", C_SUB);
        return;
    }
    for (int i = 0; i < 6 && lan_scroll + i < cnt; i++) {
        int idx = lan_scroll + i;
        int ry = 214 + i * 40;
        gfx_rrect(30, ry, GFX_W - 60, 34, 8, C_CARD, 256);
        char hip[24], meta[48];
        fmt_ip4(lan_hosts[idx].ip, hip, sizeof hip);
        const char *role = (lan_hosts[idx].ip == my_ip) ? " (Ce GamePad)" : (lan_hosts[idx].ip == my_gw) ? " (Passerelle / Box)" : "";
        snprintf(meta, sizeof meta, "%s%s", hip, role);
        gfx_text(&font_body, 44, ry + 23, meta, C_TXT);

        char lat[24]; snprintf(lat, sizeof lat, "%u ms", (unsigned)lan_hosts[idx].ms);
        gfx_text(&font_small, GFX_W - 250, ry + 22, lat, C_CYAN);
        gfx_rrect(GFX_W - 160, ry + 5, 114, 24, 7, lan_hosts[idx].http_open ? C_GREEN : C_BLUE, 256);
        gfx_text_c(&font_small, GFX_W - 103, ry + 22, lan_hosts[idx].http_open ? "HTTP :80" : "ACTIF", RGB(255, 255, 255));
    }
}

static void render_ports(void) {
    if (!net_ok) {
        gfx_rrect(16, 66, GFX_W - 32, 400, 14, C_PANEL, 256);
        gfx_text_c(&font_body, GFX_W / 2, 260, "Wi-Fi non connecte — rejoignez un reseau dans Reglages.", C_RED);
        return;
    }
    /* Target IP bar */
    gfx_rrect(16, 66, GFX_W - 32, 66, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 66, GFX_W - 32, 66, 14, 1, C_BDR);
    char tip[24]; fmt_ip4(target_ip, tip, sizeof tip);
    gfx_text(&font_small, 30, 90, "IP Cible :", C_SUB);
    gfx_text(&font_body, 30, 118, tip, C_AMBER);

    draw_btn(208, 80, 48, 38, "-10", C_CARD, C_TXT);
    draw_btn(262, 80, 44, 38, "-1",  C_CARD, C_TXT);
    draw_btn(312, 80, 44, 38, "+1",  C_CARD, C_TXT);
    draw_btn(362, 80, 48, 38, "+10", C_CARD, C_TXT);
    draw_btn(420, 80, 92, 38, "Passerelle", C_CARD, C_CYAN);
    draw_btn(520, 80, 144, 38, pscan_running ? "Scan..." : "Scanner 10 Ports", pscan_running ? C_AMBER : C_BLUE, RGB(255, 255, 255));
    draw_btn(672, 80, 150, 38, ping_on ? "Stop Ping" : "Ping Continu", ping_on ? C_RED : C_GREEN, RGB(255, 255, 255));

    /* Left: 10 TCP ports grid */
    gfx_rrect(16, 144, 412, 322, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 144, 412, 322, 14, 1, C_BDR);
    gfx_text(&font_body, 32, 174, "Ports TCP", C_TXT);
    for (int i = 0; i < 10; i++) {
        int col = i % 2, row = i / 2;
        int bx = 28 + col * 196, by = 188 + row * 54;
        px_t bg = ports[i].state == 1 ? RGB(14, 62, 46) : C_CARD;
        gfx_rrect(bx, by, 188, 46, 9, bg, 256);
        if (ports[i].state == 1) gfx_rrect_outline(bx, by, 188, 46, 9, 1, C_GREEN);
        char p1[24], p2[24];
        snprintf(p1, sizeof p1, ":%u %s", (unsigned)ports[i].port, ports[i].name);
        if (ports[i].state == 0) snprintf(p2, sizeof p2, "---");
        else if (ports[i].state == 1) snprintf(p2, sizeof p2, "OUVERT %dms", ports[i].ms);
        else snprintf(p2, sizeof p2, "Ferme");
        gfx_text(&font_small, bx + 10, by + 20, p1, C_TXT);
        gfx_text(&font_small, bx + 10, by + 39, p2, ports[i].state == 1 ? C_GREEN : C_SUB);
    }

    /* Right: Live Ping latency chart */
    gfx_rrect(442, 144, 396, 322, 14, C_PANEL, 256);
    gfx_rrect_outline(442, 144, 396, 322, 14, 1, C_BDR);
    gfx_text(&font_body, 458, 174, "Latence TCP Ping (ms)", C_CYAN);

    int gx = 458, gy = 192, gw = 364, gh = 200;
    gfx_rrect(gx, gy, gw, gh, 10, C_BG, 256);
    for (int k = 1; k < 4; k++) gfx_fill(gx, gy + (gh * k) / 4, gw, 1, RGB(26, 36, 54));

    int mn = 9999, mx = 0, sum = 0, okc = 0;
    for (int i = 0; i < ping_n; i++) {
        if (ping_hist[i] >= 0) {
            if (ping_hist[i] < mn) mn = ping_hist[i];
            if (ping_hist[i] > mx) mx = ping_hist[i];
            sum += ping_hist[i]; okc++;
        }
    }
    int scale = mx > 50 ? mx + 20 : 60;
    for (int i = 0; i < ping_n; i++) {
        int x = gx + 6 + (i * (gw - 12)) / PING_N;
        if (ping_hist[i] < 0) {
            gfx_fill(x, gy + gh - 10, 5, 8, C_RED);
        } else {
            int bh = (ping_hist[i] * (gh - 18)) / scale;
            if (bh < 3) bh = 3;
            if (bh > gh - 12) bh = gh - 12;
            px_t c = ping_hist[i] < 20 ? C_GREEN : ping_hist[i] < 80 ? C_AMBER : C_RED;
            gfx_fill(x, gy + gh - 4 - bh, 5, bh, c);
        }
    }
    char st[64];
    if (okc > 0) snprintf(st, sizeof st, "Min: %dms  |  Moy: %dms  |  Max: %dms  (%d/%d)", mn, sum / okc, mx, okc, ping_n);
    else snprintf(st, sizeof st, ping_on ? "En attente de reponse..." : "Cliquez 'Ping Continu' pour mesurer.");
    gfx_text(&font_small, 458, 424, st, C_TXT);
    gfx_text(&font_small, 458, 448, "Sonde TCP sur ports 80 / 443 (1 Hz)", C_SUB);
}

static void render_oscillo(void) {
    /* Top stats & controls */
    gfx_rrect(16, 66, GFX_W - 32, 62, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 66, GFX_W - 32, 62, 14, 1, C_BDR);

    char st[96];
    snprintf(st, sizeof st, "RMS: %5.1f dB   |   Pic: %5d   |   Freq est.: %5.0f Hz", mic_rms_db, mic_peak, mic_freq_hz);
    gfx_text(&font_small, 28, 102, st, C_GREEN);

    char gb[24], tb[24];
    snprintf(gb, sizeof gb, "Gain %dx", mic_gain);
    snprintf(tb, sizeof tb, "Zoom %dx", mic_tbase);
    draw_btn(488, 79, 98, 36, gb, C_CARD, C_CYAN);
    draw_btn(594, 79, 98, 36, tb, C_CARD, C_AMBER);
    draw_btn(700, 79, 124, 36, mic_hold ? "REPRENDRE" : "PAUSE (A)", mic_hold ? C_RED : C_GREEN, RGB(255, 255, 255));

    /* CRT Scope Screen */
    int sx = 16, sy = 140, sw = GFX_W - 32, sh = 278;
    gfx_rrect(sx, sy, sw, sh, 14, RGB(6, 16, 14), 256);
    gfx_rrect_outline(sx, sy, sw, sh, 14, 2, RGB(20, 70, 56));
    /* Graticule */
    for (int k = 1; k < 8; k++) gfx_fill(sx + (sw * k) / 8, sy + 2, 1, sh - 4, RGB(14, 42, 34));
    for (int k = 1; k < 4; k++) gfx_fill(sx + 2, sy + (sh * k) / 4, sw - 4, 1, RGB(14, 42, 34));
    gfx_fill(sx + 2, sy + sh / 2, sw - 4, 1, RGB(28, 86, 68));

    if (!mic_open_flag) {
        gfx_text_c(&font_body, GFX_W / 2, sy + sh / 2, "Micro indisponible sur cet environnement.", C_RED);
    } else {
        int mid = sy + sh / 2;
        int prev_x = sx + 6, prev_y = mid;
        for (int i = 0; i < 512; i++) {
            int x = sx + 6 + (i * (sw - 12)) / 511;
            int y = mid - (mic_disp[i] * mic_gain * (sh / 2 - 12)) / 32768;
            if (y < sy + 8) y = sy + 8;
            if (y > sy + sh - 8) y = sy + sh - 8;
            if (i > 0) d2_line(prev_x, prev_y, x, y, 1, RGB(52, 235, 165), 256);
            prev_x = x; prev_y = y;
        }
    }

    /* Bottom VU-meter bar */
    gfx_rrect(16, 428, GFX_W - 32, 38, 10, C_PANEL, 256);
    gfx_text(&font_small, 28, 452, "VU-Metre 48 kHz :", C_SUB);
    int vx = 176, vw = GFX_W - 208;
    gfx_rrect(vx, 438, vw, 18, 6, C_BG, 256);
    int pct = (int)((mic_rms_db + 60.0) * 100.0 / 60.0);
    if (pct < 0) pct = 0; if (pct > 100) pct = 100;
    int bw = (vw * pct) / 100;
    px_t vc = pct > 80 ? C_RED : pct > 55 ? C_AMBER : C_GREEN;
    if (bw > 4) gfx_rrect(vx, 438, bw, 18, 6, vc, 256);
}

static void render_gyro(void) {
    float dx = lvl_x - zero_x, dy = lvl_y - zero_y;
    int is_lvl = (fabsf(dx) < 1.0f && fabsf(dy) < 1.0f);

    /* LEFT CARD: Precision 2D Spirit Level */
    gfx_rrect(16, 66, 404, 400, 14, C_PANEL, 256);
    gfx_rrect_outline(16, 66, 404, 400, 14, 1, is_lvl ? C_GREEN : C_BDR);
    gfx_text(&font_body, 32, 96, "Niveau a Bulle 2D", is_lvl ? C_GREEN : C_AMBER);
    draw_btn(256, 76, 86, 30, "Zero (A)", C_GREEN, RGB(255, 255, 255));
    draw_btn(348, 76, 60, 30, "RAZ", C_CARD, C_TXT);

    /* Circular bullseye target */
    int cx = 218, cy = 236, R = 104;
    d2_disc(cx, cy, R, RGB(14, 34, 28), 256);
    d2_ring(cx, cy, R, 3, is_lvl ? C_GREEN : C_CYAN, 256);
    d2_ring(cx, cy, 52, 1, RGB(40, 90, 75), 256);
    d2_ring(cx, cy, 20, 2, is_lvl ? C_GREEN : RGB(80, 150, 120), 256);
    gfx_fill(cx - R + 4, cy, 2 * R - 8, 1, RGB(36, 78, 66));
    gfx_fill(cx, cy - R + 4, 1, 2 * R - 8, RGB(36, 78, 66));

    /* Bubble position (clamped inside R-16, +/-30 deg full scale) */
    float bx_f = -(dx / 30.0f) * (R - 18);
    float by_f =  (dy / 30.0f) * (R - 18);
    float dist = sqrtf(bx_f * bx_f + by_f * by_f);
    if (dist > (float)(R - 18)) { bx_f *= (R - 18) / dist; by_f *= (R - 18) / dist; }
    int bx = cx + (int)bx_f, by = cy + (int)by_f;
    d2_disc(bx, by, 16, is_lvl ? RGB(74, 222, 128) : C_AMBER, 256);
    d2_disc(bx - 4, by - 4, 5, RGB(255, 255, 255), 180);

    /* Horizontal tube bar */
    gfx_rrect(58, 356, 320, 24, 12, RGB(14, 34, 28), 256);
    gfx_rrect_outline(58, 356, 320, 24, 12, 1, C_BDR);
    int hx = 218 - (int)((dx / 30.0f) * 140.0f);
    if (hx < 74) hx = 74; if (hx > 362) hx = 362;
    d2_disc(hx, 368, 9, is_lvl ? C_GREEN : C_CYAN, 256);
    gfx_fill(218, 356, 1, 24, RGB(255, 255, 255));

    char dstr[64];
    snprintf(dstr, sizeof dstr, "Inclinaison X: %+5.1f deg   |   Y: %+5.1f deg", (double)dx, (double)dy);
    gfx_text_c(&font_small, 218, 412, dstr, is_lvl ? C_GREEN : C_TXT);
    gfx_text_c(&font_small, 218, 440, is_lvl ? "SURFACE DE NIVEAU !" : "Posez le GamePad et appuyez Zero (A) pour tarer.", is_lvl ? C_GREEN : C_SUB);

    /* RIGHT CARD: 3-axis rolling plotter */
    gfx_rrect(434, 66, 404, 400, 14, C_PANEL, 256);
    gfx_rrect_outline(434, 66, 404, 400, 14, 1, C_BDR);
    gfx_text(&font_body, 450, 96, imu_mode == 0 ? "Courbes Accelerometre" : "Courbes Gyroscope", C_CYAN);
    draw_btn(706, 76, 118, 30, imu_mode == 0 ? "Voir Gyro" : "Voir Accel", C_BLUE, RGB(255, 255, 255));

    int gx = 450, gy = 122, gw = 372, gh = 266;
    gfx_rrect(gx, gy, gw, gh, 10, C_BG, 256);
    gfx_fill(gx, gy + gh / 2, gw, 1, RGB(40, 52, 74));
    for (int k = 1; k < 4; k++) gfx_fill(gx, gy + (gh * k) / 4, gw, 1, RGB(24, 32, 48));

    px_t axc[3] = { C_RED, C_GREEN, C_BLUE };
    int mid = gy + gh / 2;
    if (imu_n >= 2) {
        for (int a = 0; a < 3; a++) {
            for (int i = 1; i < imu_n; i++) {
                int x0 = gx + ((i - 1) * (gw - 8)) / (IMU_N - 1) + 4;
                int x1 = gx + (i * (gw - 8)) / (IMU_N - 1) + 4;
                int y0 = mid - (imu_hist[a][i - 1] * (gh / 2 - 10)) / 256;
                int y1 = mid - (imu_hist[a][i] * (gh / 2 - 10)) / 256;
                if (y0 < gy + 6) y0 = gy + 6; if (y0 > gy + gh - 6) y0 = gy + gh - 6;
                if (y1 < gy + 6) y1 = gy + 6; if (y1 > gy + gh - 6) y1 = gy + gh - 6;
                d2_line(x0, y0, x1, y1, 1, axc[a], 256);
            }
        }
    }
    int last = imu_n > 0 ? imu_n - 1 : 0;
    char l1[80];
    snprintf(l1, sizeof l1, "X: %5d    Y: %5d    Z: %5d", imu_hist[0][last], imu_hist[1][last], imu_hist[2][last]);
    gfx_text(&font_small, 450, 416, l1, C_TXT);
    gfx_rrect(450, 434, 12, 12, 3, C_RED, 256);   gfx_text(&font_small, 468, 445, "Axe X", C_SUB);
    gfx_rrect(546, 434, 12, 12, 3, C_GREEN, 256); gfx_text(&font_small, 564, 445, "Axe Y", C_SUB);
    gfx_rrect(642, 434, 12, 12, 3, C_BLUE, 256);  gfx_text(&font_small, 660, 445, "Axe Z", C_SUB);
}

static void adjust_target_octet(int delta) {
    uint8_t b[4]; memcpy(b, &target_ip, 4);
    int v = (int)b[3] + delta;
    if (v < 1) v = 1; if (v > 254) v = 254;
    b[3] = (uint8_t)v;
    memcpy(&target_ip, b, 4);
    for (int i = 0; i < 10; i++) ports[i].state = 0;
    ping_n = 0;
}

int main(void) {
    wup_screen();
    sfx_init();

    if (!wup_net_init()) {
        net_ok = 1;
        wup_net_info(&my_ip, &my_mask, &my_gw, &my_dns);
        target_ip = my_gw ? my_gw : my_ip;
    }

    int was_touch = 0;
    for (;;) {
        unsigned p = wup_pressed();
        if (p & WUP_HOME) break;

        if (p & WUP_L) { tab = (tab + 3) % 4; snd_tap(); }
        if (p & WUP_R) { tab = (tab + 1) % 4; snd_tap(); }

        mic_set(tab == 2);
        if (tab == 2) mic_poll();
        if (tab == 3) imu_poll();

        if (tab == 0) {
            if ((p & WUP_UP) && lan_scroll > 0) lan_scroll--;
            if ((p & WUP_DOWN) && lan_scroll + 6 < lan_count) lan_scroll++;
        } else if (tab == 2 && (p & WUP_A)) {
            mic_hold = !mic_hold; snd_tap();
        } else if (tab == 3 && (p & WUP_A)) {
            zero_x = lvl_x; zero_y = lvl_y; snd_tap();
        }

        int tx = 0, ty = 0, down = wup_touch(&tx, &ty);
        if (down && !was_touch) {
            for (int i = 0; i < 4; i++)
                if (in_r(tx, ty, 240 + i * 130, 9, 122, 36)) { tab = i; snd_tap(); }

            if (tab == 0 && net_ok) {
                if (in_r(tx, ty, GFX_W - 186, 80, 154, 42)) {
                    if (lan_running) lan_stop = 1; else start_lan_scan();
                    snd_tap();
                } else if (in_r(tx, ty, GFX_W - 122, 178, 42, 26) && lan_scroll > 0) { lan_scroll--; snd_tap(); }
                else if (in_r(tx, ty, GFX_W - 74, 178, 42, 26) && lan_scroll + 6 < lan_count) { lan_scroll++; snd_tap(); }
                else {
                    for (int i = 0; i < 6 && lan_scroll + i < lan_count; i++) {
                        int ry = 214 + i * 40;
                        if (in_r(tx, ty, 30, ry, GFX_W - 60, 34)) {
                            target_ip = lan_hosts[lan_scroll + i].ip;
                            for (int k = 0; k < 10; k++) ports[k].state = 0;
                            ping_n = 0; tab = 1; snd_tap();
                            start_port_scan();
                            break;
                        }
                    }
                }
            } else if (tab == 1 && net_ok) {
                if (in_r(tx, ty, 208, 80, 48, 38)) { adjust_target_octet(-10); snd_tap(); }
                else if (in_r(tx, ty, 262, 80, 44, 38)) { adjust_target_octet(-1); snd_tap(); }
                else if (in_r(tx, ty, 312, 80, 44, 38)) { adjust_target_octet(+1); snd_tap(); }
                else if (in_r(tx, ty, 362, 80, 48, 38)) { adjust_target_octet(+10); snd_tap(); }
                else if (in_r(tx, ty, 420, 80, 92, 38)) { target_ip = my_gw ? my_gw : my_ip; ping_n = 0; snd_tap(); }
                else if (in_r(tx, ty, 520, 80, 144, 38)) { start_port_scan(); snd_tap(); }
                else if (in_r(tx, ty, 672, 80, 150, 38)) { toggle_ping(); snd_tap(); }
            } else if (tab == 2) {
                if (in_r(tx, ty, 488, 79, 98, 36)) { mic_gain = mic_gain == 1 ? 2 : mic_gain == 2 ? 4 : mic_gain == 4 ? 8 : 1; snd_tap(); }
                else if (in_r(tx, ty, 594, 79, 98, 36)) { mic_tbase = mic_tbase == 1 ? 2 : mic_tbase == 2 ? 4 : 1; snd_tap(); }
                else if (in_r(tx, ty, 700, 79, 124, 36)) { mic_hold = !mic_hold; snd_tap(); }
            } else if (tab == 3) {
                if (in_r(tx, ty, 256, 76, 86, 30)) { zero_x = lvl_x; zero_y = lvl_y; snd_tap(); }
                else if (in_r(tx, ty, 348, 76, 60, 30)) { zero_x = 0.0f; zero_y = 0.0f; snd_tap(); }
                else if (in_r(tx, ty, 706, 76, 118, 30)) { imu_mode = !imu_mode; imu_n = 0; snd_tap(); }
            }
        }
        was_touch = down;

        gfx_fill(0, 0, GFX_W, GFX_H, C_BG);
        draw_header();
        if (tab == 0) render_lan();
        else if (tab == 1) render_ports();
        else if (tab == 2) render_oscillo();
        else render_gyro();

        gfx_present_all();
        wup_sleep(16);
    }

    mic_set(0);
    stop_all_net();
    sfx_close();
    return 0;
}
