/* PC Monitor Pro v1.0.0 — Tableau de bord Performances PC temps reel (facon Gestionnaire des taches
 * Windows 11 -> Performance) pour Wii U GamePad (wup-homebrew).
 *
 * Reception UDP Wi-Fi port 28820 depuis WUP PC Monitor.exe (decouverte auto LAN + IP manuelle) :
 *  - Vue Globale 4 cartes cliquables (CPU, RAM, GPU, Disques & Reseau) avec courbes 60s ombrees
 *  - Onglet CPU & Coeurs (jusqu'a 32 coeurs logiques individuels + freq + uptime + processus/threads)
 *  - Onglet GPU & RAM (charge, VRAM, temperature °C, ventilateur, horloge, puissance W, composition RAM)
 *  - Onglet Disque & Reseau (activite %, Lecture/Ecriture Mo/s, espace libre C:/D:, double courbe DL/UL)
 *  - Onglet Top 8 Processus & Config (saisie IP PC, 3 themes Sombre/Clair/OLED, luminosite, alerte LED HOME) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/socket.h>
#include <poll.h>
#include <arpa/inet.h>
#include "wup.h"
#include "wup_hw.h"
#include "fs.h"
#include "littlefs/lfs.h"

WUP_APP("PC Monitor Pro");

#define PCMON_PORT  28820
#define PCMON_MAGIC 0x4D505557u /* "WUPM" */
#define HIST_N      60
#define CFG_PATH    "/save/pcmon/cfg.txt"

typedef struct __attribute__((packed)) {
    char     name[20];
    uint16_t cpu_x10;
    uint32_t ram_mb;
} pcmon_proc_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t ver;
    uint16_t seq;
    char     host_name[24];
    char     cpu_name[40];
    char     gpu_name[40];
    char     pc_ip[20];

    uint8_t  cpu_pct;
    uint8_t  cpu_cores;
    uint8_t  core_pct[32];
    uint16_t cpu_mhz;
    int16_t  cpu_temp_c;
    uint16_t proc_count;
    uint32_t thread_count;
    uint32_t uptime_s;

    uint8_t  ram_pct;
    uint8_t  rpad0;
    uint16_t rpad1;
    uint32_t ram_used_mb;
    uint32_t ram_total_mb;
    uint32_t ram_avail_mb;
    uint32_t ram_commit_mb;

    uint8_t  gpu_pct;
    uint8_t  gpu_fan_pct;
    int16_t  gpu_temp_c;
    uint32_t vram_used_mb;
    uint32_t vram_total_mb;
    uint16_t gpu_mhz;
    uint16_t gpu_power_w;

    uint8_t  disk_pct;
    uint8_t  dpad0;
    uint16_t dpad1;
    uint32_t disk_read_kbs;
    uint32_t disk_write_kbs;
    char     drv0_lbl[8];
    uint32_t drv0_free_gb10;
    uint32_t drv0_tot_gb10;
    char     drv1_lbl[8];
    uint32_t drv1_free_gb10;
    uint32_t drv1_tot_gb10;

    char     net_name[24];
    uint32_t net_rx_kbs;
    uint32_t net_tx_kbs;
    uint32_t net_link_mbps;

    pcmon_proc_t procs[8];
} pcmon_pkt_t;

/* ---- Themes (0 = Sombre Pro, 1 = Clair Moderne, 2 = Nuit OLED) ---- */
typedef struct {
    px_t bg, panel, card, bdr, txt, sub, grid;
    px_t cpu, ram, gpu, disk, net_rx, net_tx, red, amber;
} theme_t;

static const theme_t THEMES[3] = {
    { /* Sombre Pro */
        .bg = RGB(12, 16, 24), .panel = RGB(20, 26, 38), .card = RGB(26, 34, 50),
        .bdr = RGB(52, 66, 94), .txt = RGB(242, 246, 252), .sub = RGB(148, 166, 194),
        .grid = RGB(36, 46, 66),
        .cpu = RGB(14, 165, 233), .ram = RGB(168, 85, 247), .gpu = RGB(34, 197, 94),
        .disk = RGB(245, 158, 11), .net_rx = RGB(20, 184, 166), .net_tx = RGB(249, 115, 22),
        .red = RGB(239, 68, 68), .amber = RGB(245, 158, 11)
    },
    { /* Clair Moderne */
        .bg = RGB(236, 242, 250), .panel = RGB(250, 252, 255), .card = RGB(244, 248, 254),
        .bdr = RGB(186, 200, 220), .txt = RGB(18, 24, 38), .sub = RGB(84, 98, 122),
        .grid = RGB(214, 224, 238),
        .cpu = RGB(2, 132, 199), .ram = RGB(147, 51, 234), .gpu = RGB(22, 163, 74),
        .disk = RGB(217, 119, 6), .net_rx = RGB(13, 148, 136), .net_tx = RGB(234, 88, 12),
        .red = RGB(220, 38, 38), .amber = RGB(217, 119, 6)
    },
    { /* Nuit OLED */
        .bg = RGB(0, 0, 0), .panel = RGB(10, 12, 18), .card = RGB(16, 20, 30),
        .bdr = RGB(38, 48, 68), .txt = RGB(235, 242, 250), .sub = RGB(126, 142, 168),
        .grid = RGB(24, 32, 46),
        .cpu = RGB(56, 189, 248), .ram = RGB(192, 132, 252), .gpu = RGB(74, 222, 128),
        .disk = RGB(251, 191, 36), .net_rx = RGB(45, 212, 191), .net_tx = RGB(251, 146, 60),
        .red = RGB(248, 113, 113), .amber = RGB(251, 191, 36)
    }
};

/* ---- State ---- */
static int theme_idx = 0;
static int bl_pct = 80;
static int night_dim = 0;
static int led_alert = 1;
static int demo_mode = 0;
static int tab = 0; /* 0: Globale, 1: CPU, 2: GPU/RAM, 3: Disque/Net, 4: Processus/Config */
static char manual_ip[24] = "";

static pcmon_pkt_t pkt;
static int have_live = 0;
static uint32_t last_rx_ms = 0;
static uint32_t last_hello_ms = 0;
static uint32_t last_demo_ms = 0;
static int udp_fd = -1;
static int net_ok = 0;
static char pad_ip_str[24] = "Hors ligne";

/* 60-sample rolling histories */
static uint8_t  h_cpu[HIST_N];
static uint8_t  h_ram[HIST_N];
static uint8_t  h_gpu[HIST_N];
static uint8_t  h_disk[HIST_N];
static uint32_t h_rx[HIST_N];
static uint32_t h_tx[HIST_N];
static int      h_n = 0;

/* ---- Persistent Config (/save/pcmon/cfg.txt) ---- */
static void cfg_load(void) {
    if (!wup_fs_ok()) return;
    char buf[96];
    int n = fs_read(CFG_PATH, 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    int t = 0, la = 1;
    char ip[24] = "";
    int r = sscanf(buf, "%d %d %23s", &t, &la, ip);
    if (r >= 1 && t >= 0 && t < 3) theme_idx = t;
    if (r >= 2) led_alert = la ? 1 : 0;
    if (r >= 3 && strcmp(ip, "-") != 0) snprintf(manual_ip, sizeof manual_ip, "%s", ip);
}

static void cfg_save(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/pcmon");
    char buf[96];
    int n = snprintf(buf, sizeof buf, "%d %d %s\n", theme_idx, led_alert,
                     manual_ip[0] ? manual_ip : "-");
    if (n > 0) fs_write(CFG_PATH, buf, (uint32_t)n);
}

/* ---- Helpers ---- */
static int in_r(int tx, int ty, int x, int y, int w, int h) {
    return tx >= x && tx < x + w && ty >= y && ty < y + h;
}

static void draw_line(int x0, int y0, int x1, int y1, px_t col, int cx0, int cy0, int cx1, int cy1) {
    px_t *fb = gfx_fb();
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        if (x0 >= cx0 && x0 < cx1 && y0 >= cy0 && y0 < cy1) fb[y0 * GFX_W + x0] = col;
        if (x0 == x1 && y0 == y1) break;
        int e2 = err * 2;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void draw_btn(int x, int y, int w, int h, const char *lbl, px_t bg, px_t fg, px_t bdr) {
    gfx_rrect(x, y, w, h, 8, bg, 255);
    gfx_rrect_outline(x, y, w, h, 8, 1, bdr);
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 5, lbl, fg);
}

static void draw_area_chart_u8(int x, int y, int w, int h, const uint8_t *vals, int n, px_t col, const theme_t *th) {
    gfx_rrect(x, y, w, h, 6, th->bg, 255);
    gfx_rrect_outline(x, y, w, h, 6, 1, th->bdr);
    /* Grid */
    for (int i = 1; i <= 3; i++) gfx_fill(x + 1, y + (h * i) / 4, w - 2, 1, th->grid);
    for (int i = 1; i <= 5; i++) gfx_fill(x + (w * i) / 6, y + 1, 1, h - 2, th->grid);
    if (n < 2) return;

    int prev_x = -1, prev_y = -1;
    int start_slot = HIST_N - n;
    for (int i = 0; i < n; i++) {
        int v = vals[i];
        if (v > 100) v = 100;
        int px = x + 2 + ((start_slot + i) * (w - 5)) / (HIST_N - 1);
        int py = y + h - 3 - (v * (h - 6)) / 100;
        if (prev_x >= 0) {
            /* Shaded vertical fill under segment */
            int x_from = prev_x < px ? prev_x : px;
            int x_to   = prev_x < px ? px : prev_x;
            int span   = x_to - x_from;
            for (int sx = x_from; sx <= x_to; sx++) {
                int sy = span > 0 ? prev_y + ((py - prev_y) * (sx - x_from)) / span : py;
                int fh = (y + h - 2) - sy;
                if (fh > 0) gfx_fill_a(sx, sy, 1, fh, col, 48);
            }
            draw_line(prev_x, prev_y, px, py, col, x + 1, y + 1, x + w - 1, y + h - 1);
            draw_line(prev_x, prev_y + 1, px, py + 1, col, x + 1, y + 1, x + w - 1, y + h - 1);
        }
        prev_x = px; prev_y = py;
    }
}

static void draw_dual_net_chart(int x, int y, int w, int h, const uint32_t *rx, const uint32_t *tx, int n, const theme_t *th) {
    gfx_rrect(x, y, w, h, 6, th->bg, 255);
    gfx_rrect_outline(x, y, w, h, 6, 1, th->bdr);
    for (int i = 1; i <= 3; i++) gfx_fill(x + 1, y + (h * i) / 4, w - 2, 1, th->grid);
    for (int i = 1; i <= 5; i++) gfx_fill(x + (w * i) / 6, y + 1, 1, h - 2, th->grid);
    if (n < 2) return;

    uint32_t vmax = 256; /* min scale 256 KB/s */
    for (int i = 0; i < n; i++) {
        if (rx[i] > vmax) vmax = rx[i];
        if (tx[i] > vmax) vmax = tx[i];
    }
    int start_slot = HIST_N - n;
    for (int series = 0; series < 2; series++) {
        const uint32_t *arr = series == 0 ? rx : tx;
        px_t col = series == 0 ? th->net_rx : th->net_tx;
        int prev_x = -1, prev_y = -1;
        for (int i = 0; i < n; i++) {
            int px = x + 2 + ((start_slot + i) * (w - 5)) / (HIST_N - 1);
            int py = y + h - 3 - (int)(((uint64_t)arr[i] * (uint64_t)(h - 8)) / vmax);
            if (prev_x >= 0) {
                if (series == 0) {
                    int span = px - prev_x;
                    for (int sx = prev_x; sx <= px; sx++) {
                        int sy = span > 0 ? prev_y + ((py - prev_y) * (sx - prev_x)) / span : py;
                        int fh = (y + h - 2) - sy;
                        if (fh > 0) gfx_fill_a(sx, sy, 1, fh, col, 40);
                    }
                }
                draw_line(prev_x, prev_y, px, py, col, x + 1, y + 1, x + w - 1, y + h - 1);
                draw_line(prev_x, prev_y + 1, px, py + 1, col, x + 1, y + 1, x + w - 1, y + h - 1);
            }
            prev_x = px; prev_y = py;
        }
    }
}

static void push_history(const pcmon_pkt_t *p) {
    if (h_n < HIST_N) {
        h_cpu[h_n]  = p->cpu_pct;
        h_ram[h_n]  = p->ram_pct;
        h_gpu[h_n]  = p->gpu_pct;
        h_disk[h_n] = p->disk_pct;
        h_rx[h_n]   = p->net_rx_kbs;
        h_tx[h_n]   = p->net_tx_kbs;
        h_n++;
    } else {
        memmove(h_cpu,  h_cpu + 1,  HIST_N - 1); h_cpu[HIST_N - 1]  = p->cpu_pct;
        memmove(h_ram,  h_ram + 1,  HIST_N - 1); h_ram[HIST_N - 1]  = p->ram_pct;
        memmove(h_gpu,  h_gpu + 1,  HIST_N - 1); h_gpu[HIST_N - 1]  = p->gpu_pct;
        memmove(h_disk, h_disk + 1, HIST_N - 1); h_disk[HIST_N - 1] = p->disk_pct;
        memmove(h_rx,   h_rx + 1,   (HIST_N - 1) * sizeof(uint32_t)); h_rx[HIST_N - 1] = p->net_rx_kbs;
        memmove(h_tx,   h_tx + 1,   (HIST_N - 1) * sizeof(uint32_t)); h_tx[HIST_N - 1] = p->net_tx_kbs;
    }
}

/* ---- Realistic Offline Demo Data Generator (so user can preview UI immediately) ---- */
static uint32_t demo_rng = 0x517CC1B7u;
static uint32_t drand(void) { demo_rng = demo_rng * 1664525u + 1013904223u; return demo_rng >> 16; }

static void tick_demo_data(uint32_t up_s) {
    pkt.magic = PCMON_MAGIC; pkt.ver = 1; pkt.seq++;
    snprintf(pkt.host_name, sizeof pkt.host_name, "PC-DEMO");
    snprintf(pkt.cpu_name,  sizeof pkt.cpu_name,  "Intel Core i7-12700K");
    snprintf(pkt.gpu_name,  sizeof pkt.gpu_name,  "NVIDIA GeForce RTX 3070");
    snprintf(pkt.pc_ip,     sizeof pkt.pc_ip,     "192.168.1.42");

    int c = 28 + (int)(drand() % 28);
    pkt.cpu_pct = (uint8_t)c;
    pkt.cpu_cores = 16;
    for (int i = 0; i < 16; i++) {
        int v = c - 15 + (int)(drand() % 42);
        if (v < 3) v = 3; if (v > 98) v = 98;
        pkt.core_pct[i] = (uint8_t)v;
    }
    pkt.cpu_mhz = 4680;
    pkt.cpu_temp_c = (int16_t)(48 + (c / 4));
    pkt.proc_count = 186;
    pkt.thread_count = 2940;
    pkt.uptime_s = 14820u + up_s;

    pkt.ram_total_mb = 32768;
    pkt.ram_used_mb  = 14120 + (drand() % 450);
    pkt.ram_avail_mb = pkt.ram_total_mb - pkt.ram_used_mb;
    pkt.ram_commit_mb = pkt.ram_used_mb + 3400;
    pkt.ram_pct = (uint8_t)((pkt.ram_used_mb * 100u) / pkt.ram_total_mb);

    pkt.gpu_pct = (uint8_t)(22 + (drand() % 38));
    pkt.gpu_temp_c = (int16_t)(52 + (pkt.gpu_pct / 5));
    pkt.gpu_fan_pct = (uint8_t)(38 + (pkt.gpu_pct / 4));
    pkt.vram_total_mb = 8192;
    pkt.vram_used_mb = 3120 + (drand() % 240);
    pkt.gpu_mhz = 1815;
    pkt.gpu_power_w = (uint16_t)(62 + pkt.gpu_pct);

    pkt.disk_pct = (uint8_t)(4 + (drand() % 24));
    pkt.disk_read_kbs = 2400 + (drand() % 28000);
    pkt.disk_write_kbs = 800 + (drand() % 14000);
    snprintf(pkt.drv0_lbl, sizeof pkt.drv0_lbl, "C:");
    pkt.drv0_free_gb10 = 1845; pkt.drv0_tot_gb10 = 9310;
    snprintf(pkt.drv1_lbl, sizeof pkt.drv1_lbl, "D:");
    pkt.drv1_free_gb10 = 6120; pkt.drv1_tot_gb10 = 18620;

    snprintf(pkt.net_name, sizeof pkt.net_name, "Ethernet");
    pkt.net_rx_kbs = 350 + (drand() % 4200);
    pkt.net_tx_kbs = 80 + (drand() % 850);
    pkt.net_link_mbps = 1000;

    static const char *const pnames[8] = {
        "brave", "devenv", "WUP PC Monitor", "mysqld", "Code", "explorer", "svchost", "Discord"
    };
    static const uint32_t prams[8] = { 1840, 1420, 48, 312, 680, 165, 112, 420 };
    for (int i = 0; i < 8; i++) {
        snprintf(pkt.procs[i].name, sizeof pkt.procs[i].name, "%s", pnames[i]);
        pkt.procs[i].cpu_x10 = (uint16_t)(i == 0 ? 115 + (drand() % 45) : (8 - i) * 14 + (drand() % 18));
        pkt.procs[i].ram_mb  = prams[i];
    }
    push_history(&pkt);
}

/* ---- Networking (Non-Blocking UDP 28820) ---- */
static void net_setup(void) {
    if (wup_net_init() != 0) return;
    net_ok = 1;
    uint32_t ip = wup_net_ip();
    if (ip) {
        snprintf(pad_ip_str, sizeof pad_ip_str, "%u.%u.%u.%u",
                 (unsigned)(ip & 255), (unsigned)((ip >> 8) & 255),
                 (unsigned)((ip >> 16) & 255), (unsigned)((ip >> 24) & 255));
    }
    udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp_fd >= 0) {
        int yes = 1;
        setsockopt(udp_fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);
        setsockopt(udp_fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
        struct sockaddr_in sa;
        memset(&sa, 0, sizeof sa);
        sa.sin_family = AF_INET;
        sa.sin_port = htons(PCMON_PORT);
        sa.sin_addr.s_addr = INADDR_ANY;
        bind(udp_fd, (struct sockaddr *)&sa, sizeof sa);
    }
}

static void net_send_hello(void) {
    if (udp_fd < 0 || !net_ok) return;
    static const char msg[] = "WUPM_HELLO";
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof dst);
    dst.sin_family = AF_INET;
    dst.sin_port = htons(PCMON_PORT);

    /* 1. Manual IP unicast if configured */
    if (manual_ip[0] && inet_aton(manual_ip, &dst.sin_addr)) {
        sendto(udp_fd, msg, sizeof(msg) - 1, 0, (struct sockaddr *)&dst, sizeof dst);
    }
    /* 2. Subnet broadcast + global broadcast for auto-discovery */
    uint32_t ip = wup_net_ip();
    if (ip) {
        dst.sin_addr.s_addr = (ip & 0x00FFFFFFu) | 0xFF000000u;
        sendto(udp_fd, msg, sizeof(msg) - 1, 0, (struct sockaddr *)&dst, sizeof dst);
    }
    dst.sin_addr.s_addr = 0xFFFFFFFFu;
    sendto(udp_fd, msg, sizeof(msg) - 1, 0, (struct sockaddr *)&dst, sizeof dst);
}

static int net_poll_rx(uint32_t now_ms) {
    if (udp_fd < 0) return 0;
    int got = 0;
    for (int k = 0; k < 4; k++) {
        struct pollfd pfd = { .fd = udp_fd, .events = POLLIN, .revents = 0 };
        if (poll(&pfd, 1, 0) <= 0 || !(pfd.revents & POLLIN)) break;
        pcmon_pkt_t tmp;
        struct sockaddr_in from;
        socklen_t flen = sizeof from;
        int n = recvfrom(udp_fd, &tmp, sizeof tmp, 0, (struct sockaddr *)&from, &flen);
        if (n >= (int)sizeof(pcmon_pkt_t) && tmp.magic == PCMON_MAGIC && tmp.ver == 1) {
            pkt = tmp;
            pkt.host_name[23] = 0; pkt.cpu_name[39] = 0; pkt.gpu_name[39] = 0;
            pkt.pc_ip[19] = 0; pkt.net_name[23] = 0; pkt.drv0_lbl[7] = 0; pkt.drv1_lbl[7] = 0;
            for (int i = 0; i < 8; i++) pkt.procs[i].name[19] = 0;
            if (!have_live) h_n = 0; /* clear demo history when live PC connects */
            have_live = 1;
            demo_mode = 0;
            last_rx_ms = now_ms;
            push_history(&pkt);
            got = 1;
        }
    }
    return got;
}

static void fmt_rate(char *out, size_t sz, uint32_t kbs) {
    if (kbs >= 1024u) snprintf(out, sz, "%u.%u Mo/s", (unsigned)(kbs / 1024u), (unsigned)((kbs % 1024u) * 10u / 1024u));
    else              snprintf(out, sz, "%u Ko/s", (unsigned)kbs);
}

/* ---- Rendering: Header & Bottom Tab Bar ---- */
static void draw_header(const theme_t *th, uint32_t now_ms) {
    gfx_fill(0, 0, GFX_W, 50, th->panel);
    gfx_fill(0, 49, GFX_W, 1, th->bdr);

    gfx_rrect(12, 9, 34, 32, 8, th->cpu, 255);
    gfx_text_c(&font_small, 29, 30, "PC", RGB(255, 255, 255));
    gfx_text(&font_body, 54, 32, "PC Monitor Pro", th->txt);

    /* Connection status pill */
    int online = (have_live && (now_ms - last_rx_ms) < 4000u);
    char st[48];
    px_t dot_c;
    if (online) {
        snprintf(st, sizeof st, "%s (%s)", pkt.host_name, pkt.pc_ip);
        dot_c = th->gpu;
    } else if (demo_mode) {
        snprintf(st, sizeof st, "MODE DEMO (Hors ligne)");
        dot_c = th->cpu;
    } else {
        snprintf(st, sizeof st, "Attente PC... UDP:%d", PCMON_PORT);
        dot_c = th->amber;
    }
    gfx_rrect(224, 10, 266, 30, 14, th->card, 255);
    gfx_rrect_outline(224, 10, 266, 30, 14, 1, online ? th->gpu : th->bdr);
    gfx_rrect(236, 21, 8, 8, 4, dot_c, 255);
    gfx_text(&font_small, 252, 30, st, th->txt);

    /* Theme, Night & Battery controls on right */
    static const char *const tlbl[3] = { "Sombre", "Clair", "OLED" };
    draw_btn(502, 10, 82, 30, tlbl[theme_idx], th->card, th->txt, th->bdr);
    draw_btn(592, 10, 74, 30, night_dim ? "Nuit*" : "Nuit", night_dim ? th->cpu : th->card,
             night_dim ? RGB(255,255,255) : th->txt, th->bdr);

    int chg = 0, bat = wup_battery(&chg);
    if (bat < 0) bat = 0;
    char bb[24];
    snprintf(bb, sizeof bb, "%d%%%s", bat, chg ? "+" : "");
    gfx_text(&font_small, 678, 30, bb, bat <= 20 ? th->red : th->sub);
    draw_btn(742, 10, 98, 30, "HOME Quit", th->card, th->sub, th->bdr);
}

static void draw_bottom_tabs(const theme_t *th) {
    gfx_fill(0, 432, GFX_W, 48, th->panel);
    gfx_fill(0, 432, GFX_W, 1, th->bdr);
    static const char *const names[5] = {
        "1. Globale", "2. CPU/Coeurs", "3. GPU & RAM", "4. Disque/Net", "5. Proc/Cfg"
    };
    for (int i = 0; i < 5; i++) {
        int bx = 10 + i * 168;
        int on = (tab == i);
        draw_btn(bx, 439, 160, 34, names[i], on ? th->cpu : th->card,
                 on ? RGB(255, 255, 255) : th->sub, on ? th->cpu : th->bdr);
    }
}

/* ---- Tab 0: Vue Globale (4 clickable Task Manager cards!) ---- */
static void render_tab_overview(const theme_t *th, uint32_t now_ms) {
    int online = (have_live && (now_ms - last_rx_ms) < 4000u) || demo_mode;
    if (!online) {
        gfx_rrect(82, 92, 690, 290, 14, th->panel, 255);
        gfx_rrect_outline(82, 92, 690, 290, 14, 2, th->cpu);
        gfx_text_c(&font_title, 427, 144, "En attente de votre PC Windows...", th->cpu);
        gfx_text_c(&font_body,  427, 184, "1. Lancez 'WUP PC Monitor.exe' sur votre PC (ou depuis WUP Manager)", th->txt);
        gfx_text_c(&font_small, 427, 214, "2. Assurez-vous que le PC et le GamePad sont sur le meme Wi-Fi (UDP 28820)", th->sub);
        char ipb[64];
        snprintf(ipb, sizeof ipb, "IP GamePad : %s   |   IP PC cible : %s",
                 pad_ip_str, manual_ip[0] ? manual_ip : "Auto-detection LAN");
        gfx_text_c(&font_small, 427, 248, ipb, th->gpu);
        draw_btn(207, 286, 206, 44, "Apercu Mode Demo", th->cpu, RGB(255,255,255), th->cpu);
        draw_btn(437, 286, 210, 44, "Saisir IP PC (Cfg)", th->card, th->txt, th->bdr);
        return;
    }

    char s1[64], s2[64];
    /* Card 1: CPU (top-left) */
    gfx_rrect(14, 60, 408, 178, 12, th->panel, 255);
    gfx_rrect_outline(14, 60, 408, 178, 12, 1, th->bdr);
    gfx_text(&font_body, 28, 84, "CPU", th->cpu);
    snprintf(s1, sizeof s1, "%u%%", (unsigned)pkt.cpu_pct);
    gfx_text(&font_big, 296, 98, s1, pkt.cpu_pct >= 85 ? th->red : th->cpu);
    snprintf(s2, sizeof s2, "%.28s", pkt.cpu_name);
    gfx_text(&font_small, 28, 104, s2, th->sub);
    if (pkt.cpu_temp_c >= 0)
        snprintf(s2, sizeof s2, "%u coeurs | %u.%02u GHz | %d C", pkt.cpu_cores, pkt.cpu_mhz/1000, (pkt.cpu_mhz%1000)/10, pkt.cpu_temp_c);
    else
        snprintf(s2, sizeof s2, "%u coeurs | %u.%02u GHz | %u proc", pkt.cpu_cores, pkt.cpu_mhz/1000, (pkt.cpu_mhz%1000)/10, pkt.proc_count);
    gfx_text(&font_small, 28, 124, s2, th->txt);
    draw_area_chart_u8(26, 134, 384, 92, h_cpu, h_n, th->cpu, th);

    /* Card 2: RAM (top-right) */
    gfx_rrect(432, 60, 408, 178, 12, th->panel, 255);
    gfx_rrect_outline(432, 60, 408, 178, 12, 1, th->bdr);
    gfx_text(&font_body, 446, 84, "MEMOIRE (RAM)", th->ram);
    snprintf(s1, sizeof s1, "%u%%", (unsigned)pkt.ram_pct);
    gfx_text(&font_big, 714, 98, s1, pkt.ram_pct >= 88 ? th->red : th->ram);
    snprintf(s2, sizeof s2, "%u.%u / %u.%u Go utilises",
             (unsigned)(pkt.ram_used_mb/1024u), (unsigned)((pkt.ram_used_mb%1024u)*10u/1024u),
             (unsigned)(pkt.ram_total_mb/1024u), (unsigned)((pkt.ram_total_mb%1024u)*10u/1024u));
    gfx_text(&font_small, 446, 104, s2, th->txt);
    snprintf(s2, sizeof s2, "Libre: %u.%u Go | Validee: %u.%u Go",
             (unsigned)(pkt.ram_avail_mb/1024u), (unsigned)((pkt.ram_avail_mb%1024u)*10u/1024u),
             (unsigned)(pkt.ram_commit_mb/1024u), (unsigned)((pkt.ram_commit_mb%1024u)*10u/1024u));
    gfx_text(&font_small, 446, 124, s2, th->sub);
    draw_area_chart_u8(444, 134, 384, 92, h_ram, h_n, th->ram, th);

    /* Card 3: GPU (bottom-left) */
    gfx_rrect(14, 246, 408, 178, 12, th->panel, 255);
    gfx_rrect_outline(14, 246, 408, 178, 12, 1, th->bdr);
    gfx_text(&font_body, 28, 270, "GPU", th->gpu);
    snprintf(s1, sizeof s1, "%u%%", (unsigned)pkt.gpu_pct);
    gfx_text(&font_big, 296, 284, s1, (pkt.gpu_temp_c >= 85 || pkt.gpu_pct >= 90) ? th->red : th->gpu);
    snprintf(s2, sizeof s2, "%.28s", pkt.gpu_name);
    gfx_text(&font_small, 28, 290, s2, th->sub);
    if (pkt.gpu_temp_c >= 0)
        snprintf(s2, sizeof s2, "VRAM %u.%u/%u.%u Go | %d C | %uW",
                 (unsigned)(pkt.vram_used_mb/1024u), (unsigned)((pkt.vram_used_mb%1024u)*10u/1024u),
                 (unsigned)(pkt.vram_total_mb/1024u), (unsigned)((pkt.vram_total_mb%1024u)*10u/1024u),
                 pkt.gpu_temp_c, pkt.gpu_power_w);
    else
        snprintf(s2, sizeof s2, "VRAM %u.%u / %u.%u Go",
                 (unsigned)(pkt.vram_used_mb/1024u), (unsigned)((pkt.vram_used_mb%1024u)*10u/1024u),
                 (unsigned)(pkt.vram_total_mb/1024u), (unsigned)((pkt.vram_total_mb%1024u)*10u/1024u));
    gfx_text(&font_small, 28, 310, s2, th->txt);
    draw_area_chart_u8(26, 320, 384, 92, h_gpu, h_n, th->gpu, th);

    /* Card 4: Disk & Network (bottom-right) */
    gfx_rrect(432, 246, 408, 178, 12, th->panel, 255);
    gfx_rrect_outline(432, 246, 408, 178, 12, 1, th->bdr);
    gfx_text(&font_body, 446, 270, "DISQUES & RESEAU", th->disk);
    snprintf(s1, sizeof s1, "%u%%", (unsigned)pkt.disk_pct);
    gfx_text(&font_big, 714, 284, s1, th->disk);
    char rr[24], rw[24], nrx[24], ntx[24];
    fmt_rate(rr, sizeof rr, pkt.disk_read_kbs);
    fmt_rate(rw, sizeof rw, pkt.disk_write_kbs);
    fmt_rate(nrx, sizeof nrx, pkt.net_rx_kbs);
    fmt_rate(ntx, sizeof ntx, pkt.net_tx_kbs);
    snprintf(s2, sizeof s2, "SSD L:%s  E:%s", rr, rw);
    gfx_text(&font_small, 446, 290, s2, th->txt);
    snprintf(s2, sizeof s2, "Net DL:%s  UL:%s", nrx, ntx);
    gfx_text(&font_small, 446, 310, s2, th->net_rx);
    draw_dual_net_chart(444, 320, 384, 92, h_rx, h_tx, h_n, th);
}

/* ---- Tab 1: Fullscreen CPU & Individual Logical Cores ---- */
static void render_tab_cpu(const theme_t *th) {
    gfx_rrect(14, 60, 442, 364, 12, th->panel, 255);
    gfx_rrect_outline(14, 60, 442, 364, 12, 1, th->bdr);
    gfx_text(&font_body, 28, 86, "PROCESSEUR (CPU)", th->cpu);
    char b[64];
    snprintf(b, sizeof b, "%u%%", (unsigned)pkt.cpu_pct);
    gfx_text(&font_big, 344, 102, b, pkt.cpu_pct >= 85 ? th->red : th->cpu);
    gfx_text(&font_small, 28, 108, pkt.cpu_name, th->txt);
    draw_area_chart_u8(26, 122, 418, 178, h_cpu, h_n, th->cpu, th);

    /* KPIs below CPU chart */
    uint32_t uh = pkt.uptime_s / 3600u, um = (pkt.uptime_s % 3600u) / 60u;
    snprintf(b, sizeof b, "Frequence : %u.%02u GHz   |   Coeurs : %u",
             pkt.cpu_mhz/1000, (pkt.cpu_mhz%1000)/10, pkt.cpu_cores);
    gfx_text(&font_small, 28, 326, b, th->txt);
    snprintf(b, sizeof b, "Processus : %u   |   Threads : %lu", pkt.proc_count, (unsigned long)pkt.thread_count);
    gfx_text(&font_small, 28, 352, b, th->sub);
    if (pkt.cpu_temp_c >= 0)
        snprintf(b, sizeof b, "Temperature : %d C   |   Uptime : %luh %02lum", pkt.cpu_temp_c, (unsigned long)uh, (unsigned long)um);
    else
        snprintf(b, sizeof b, "Uptime PC : %luh %02lum   |   Hote : %s", (unsigned long)uh, (unsigned long)um, pkt.host_name);
    gfx_text(&font_small, 28, 378, b, th->cpu);
    gfx_text(&font_small, 28, 404, "Appuyez sur [B] pour revenir a la Vue Globale", th->sub);

    /* Right panel: Per-Core Bars (adaptive up to 32 cores!) */
    gfx_rrect(466, 60, 374, 364, 12, th->panel, 255);
    gfx_rrect_outline(466, 60, 374, 364, 12, 1, th->bdr);
    int nc = pkt.cpu_cores;
    if (nc < 1) nc = 1; if (nc > 32) nc = 32;
    snprintf(b, sizeof b, "CHARGE PAR COEUR (%d)", nc);
    gfx_text(&font_body, 480, 86, b, th->txt);

    int cols = (nc <= 8) ? 1 : (nc <= 16) ? 2 : 4;
    int rows = (nc + cols - 1) / cols;
    int cell_w = (346 - (cols - 1) * 8) / cols;
    int cell_h = (314 - (rows - 1) * 4) / rows;
    if (cell_h > 36) cell_h = 36;

    for (int i = 0; i < nc; i++) {
        int col = i % cols, row = i / cols;
        int cx = 480 + col * (cell_w + 8);
        int cy = 100 + row * (cell_h + 4);
        int v = pkt.core_pct[i];
        px_t cc = v >= 85 ? th->red : v >= 60 ? th->amber : th->cpu;
        gfx_rrect(cx, cy, cell_w, cell_h, 5, th->bg, 255);
        int fw = ((cell_w - 4) * v) / 100;
        if (fw > 2) gfx_rrect(cx + 2, cy + 2, fw, cell_h - 4, 4, cc, 175);
        gfx_rrect_outline(cx, cy, cell_w, cell_h, 5, 1, th->bdr);
        if (cols <= 2) snprintf(b, sizeof b, "C%d  %d%%", i, v);
        else           snprintf(b, sizeof b, "%d:%d", i, v);
        gfx_text(&font_small, cx + 6, cy + cell_h / 2 + 5, b, th->txt);
    }
}

/* ---- Tab 2: Fullscreen GPU & RAM ---- */
static void render_tab_gpu_ram(const theme_t *th) {
    char b[80];
    /* Left: GPU */
    gfx_rrect(14, 60, 408, 364, 12, th->panel, 255);
    gfx_rrect_outline(14, 60, 408, 364, 12, 1, th->bdr);
    gfx_text(&font_body, 28, 86, "CARTE GRAPHIQUE (GPU)", th->gpu);
    snprintf(b, sizeof b, "%u%%", (unsigned)pkt.gpu_pct);
    gfx_text(&font_big, 304, 102, b, pkt.gpu_pct >= 90 ? th->red : th->gpu);
    gfx_text(&font_small, 28, 108, pkt.gpu_name, th->txt);
    draw_area_chart_u8(26, 122, 384, 146, h_gpu, h_n, th->gpu, th);

    /* VRAM Bar */
    int vpct = pkt.vram_total_mb ? (int)((pkt.vram_used_mb * 100u) / pkt.vram_total_mb) : 0;
    if (vpct > 100) vpct = 100;
    snprintf(b, sizeof b, "VRAM : %u.%u / %u.%u Go (%d%%)",
             (unsigned)(pkt.vram_used_mb/1024u), (unsigned)((pkt.vram_used_mb%1024u)*10u/1024u),
             (unsigned)(pkt.vram_total_mb/1024u), (unsigned)((pkt.vram_total_mb%1024u)*10u/1024u), vpct);
    gfx_text(&font_small, 28, 294, b, th->txt);
    gfx_rrect(28, 304, 380, 14, 5, th->bg, 255);
    if (vpct > 0) gfx_rrect(30, 306, (376 * vpct) / 100, 10, 4, th->gpu, 255);

    snprintf(b, sizeof b, "Temperature : %s   |   Ventilateur : %s",
             pkt.gpu_temp_c >= 0 ? "" : "N/A", pkt.gpu_fan_pct <= 100 ? "" : "N/A");
    if (pkt.gpu_temp_c >= 0 && pkt.gpu_fan_pct <= 100)
        snprintf(b, sizeof b, "Temperature : %d C   |   Ventilateur : %u%%", pkt.gpu_temp_c, pkt.gpu_fan_pct);
    else if (pkt.gpu_temp_c >= 0)
        snprintf(b, sizeof b, "Temperature : %d C   |   Ventilateur : N/A", pkt.gpu_temp_c);
    gfx_text(&font_small, 28, 344, b, pkt.gpu_temp_c >= 82 ? th->red : th->txt);

    snprintf(b, sizeof b, "Horloge GPU : %u MHz   |   Puissance : %u W", pkt.gpu_mhz, pkt.gpu_power_w);
    gfx_text(&font_small, 28, 372, b, th->sub);

    /* Right: RAM */
    gfx_rrect(432, 60, 408, 364, 12, th->panel, 255);
    gfx_rrect_outline(432, 60, 408, 364, 12, 1, th->bdr);
    gfx_text(&font_body, 446, 86, "MEMOIRE VIVE (RAM)", th->ram);
    snprintf(b, sizeof b, "%u%%", (unsigned)pkt.ram_pct);
    gfx_text(&font_big, 722, 102, b, pkt.ram_pct >= 88 ? th->red : th->ram);
    snprintf(b, sizeof b, "%u.%u Go / %u.%u Go",
             (unsigned)(pkt.ram_used_mb/1024u), (unsigned)((pkt.ram_used_mb%1024u)*10u/1024u),
             (unsigned)(pkt.ram_total_mb/1024u), (unsigned)((pkt.ram_total_mb%1024u)*10u/1024u));
    gfx_text(&font_small, 446, 108, b, th->txt);
    draw_area_chart_u8(444, 122, 384, 146, h_ram, h_n, th->ram, th);

    /* Composition bar */
    gfx_text(&font_small, 446, 294, "Composition memoire :", th->txt);
    gfx_rrect(446, 304, 380, 18, 6, th->bg, 255);
    int rw = (376 * pkt.ram_pct) / 100;
    if (rw > 2) gfx_rrect(448, 306, rw, 14, 5, th->ram, 255);
    snprintf(b, sizeof b, "Utilisee : %u Mo (%u.%u Go)",
             (unsigned)pkt.ram_used_mb, (unsigned)(pkt.ram_used_mb/1024u), (unsigned)((pkt.ram_used_mb%1024u)*10u/1024u));
    gfx_text(&font_small, 446, 346, b, th->txt);
    snprintf(b, sizeof b, "Disponible : %u Mo (%u.%u Go)",
             (unsigned)pkt.ram_avail_mb, (unsigned)(pkt.ram_avail_mb/1024u), (unsigned)((pkt.ram_avail_mb%1024u)*10u/1024u));
    gfx_text(&font_small, 446, 372, b, th->gpu);
    snprintf(b, sizeof b, "Memoire validee : %u.%u Go",
             (unsigned)(pkt.ram_commit_mb/1024u), (unsigned)((pkt.ram_commit_mb%1024u)*10u/1024u));
    gfx_text(&font_small, 446, 398, b, th->sub);
}

/* ---- Tab 3: Fullscreen Disks & Network ---- */
static void draw_drive_bar(int x, int y, int w, const char *lbl, uint32_t free10, uint32_t tot10, const theme_t *th) {
    if (!lbl[0] || tot10 == 0) return;
    uint32_t used10 = tot10 > free10 ? tot10 - free10 : 0;
    int pct = (int)((used10 * 100u) / tot10);
    px_t c = pct >= 90 ? th->red : pct >= 75 ? th->amber : th->disk;
    char b[64];
    snprintf(b, sizeof b, "Disque %s  %u.%u Go libres / %u.%u Go (%d%%)",
             lbl, (unsigned)(free10/10u), (unsigned)(free10%10u),
             (unsigned)(tot10/10u), (unsigned)(tot10%10u), pct);
    gfx_text(&font_small, x, y, b, th->txt);
    gfx_rrect(x, y + 8, w, 12, 4, th->bg, 255);
    if (pct > 0) gfx_rrect(x + 2, y + 10, ((w - 4) * pct) / 100, 8, 3, c, 255);
}

static void render_tab_disk_net(const theme_t *th) {
    char b[80], r1[24], r2[24];
    /* Left: Disks */
    gfx_rrect(14, 60, 408, 364, 12, th->panel, 255);
    gfx_rrect_outline(14, 60, 408, 364, 12, 1, th->bdr);
    gfx_text(&font_body, 28, 86, "STOCKAGE (SSD / HDD)", th->disk);
    snprintf(b, sizeof b, "%u%%", (unsigned)pkt.disk_pct);
    gfx_text(&font_big, 304, 102, b, th->disk);
    fmt_rate(r1, sizeof r1, pkt.disk_read_kbs);
    fmt_rate(r2, sizeof r2, pkt.disk_write_kbs);
    snprintf(b, sizeof b, "Lecture : %s   |   Ecriture : %s", r1, r2);
    gfx_text(&font_small, 28, 108, b, th->txt);
    draw_area_chart_u8(26, 122, 384, 152, h_disk, h_n, th->disk, th);

    draw_drive_bar(28, 304, 380, pkt.drv0_lbl, pkt.drv0_free_gb10, pkt.drv0_tot_gb10, th);
    draw_drive_bar(28, 356, 380, pkt.drv1_lbl, pkt.drv1_free_gb10, pkt.drv1_tot_gb10, th);

    /* Right: Network */
    gfx_rrect(432, 60, 408, 364, 12, th->panel, 255);
    gfx_rrect_outline(432, 60, 408, 364, 12, 1, th->bdr);
    gfx_text(&font_body, 446, 86, "RESEAU (ETHERNET / WI-FI)", th->net_rx);
    snprintf(b, sizeof b, "%s  (%u Mbps)", pkt.net_name, (unsigned)pkt.net_link_mbps);
    gfx_text(&font_small, 446, 108, b, th->sub);
    draw_dual_net_chart(444, 122, 384, 174, h_rx, h_tx, h_n, th);

    fmt_rate(r1, sizeof r1, pkt.net_rx_kbs);
    fmt_rate(r2, sizeof r2, pkt.net_tx_kbs);
    snprintf(b, sizeof b, "Reception (DL) : %s", r1);
    gfx_text(&font_body, 446, 330, b, th->net_rx);
    snprintf(b, sizeof b, "Envoi     (UL) : %s", r2);
    gfx_text(&font_body, 446, 360, b, th->net_tx);
    snprintf(b, sizeof b, "IP PC : %s   |   IP GamePad : %s", pkt.pc_ip, pad_ip_str);
    gfx_text(&font_small, 446, 396, b, th->sub);
}

/* ---- Tab 4: Top 8 Processes + IP Keypad & Settings ---- */
static void render_tab_procs_cfg(const theme_t *th) {
    /* Left: Top 8 Processes */
    gfx_rrect(14, 60, 442, 364, 12, th->panel, 255);
    gfx_rrect_outline(14, 60, 442, 364, 12, 1, th->bdr);
    gfx_text(&font_body, 28, 86, "TOP 8 PROCESSUS PC", th->cpu);
    gfx_text(&font_small, 28, 108, "Application", th->sub);
    gfx_text(&font_small, 254, 108, "CPU", th->sub);
    gfx_text(&font_small, 358, 108, "RAM", th->sub);
    gfx_fill(26, 114, 418, 1, th->bdr);

    char b[48];
    for (int i = 0; i < 8; i++) {
        int ry = 122 + i * 36;
        gfx_rrect(24, ry, 422, 31, 6, th->card, 255);
        const pcmon_proc_t *pr = &pkt.procs[i];
        if (pr->name[0]) {
            gfx_text(&font_small, 34, ry + 20, pr->name, th->txt);
            /* Mini CPU bar */
            int cp = pr->cpu_x10 / 10;
            if (cp > 100) cp = 100;
            gfx_rrect(226, ry + 10, 56, 10, 3, th->bg, 255);
            if (cp > 0) gfx_rrect(227, ry + 11, (54 * cp) / 100, 8, 2, cp >= 40 ? th->amber : th->cpu, 255);
            snprintf(b, sizeof b, "%u.%u%%", (unsigned)(pr->cpu_x10/10u), (unsigned)(pr->cpu_x10%10u));
            gfx_text(&font_small, 288, ry + 20, b, th->cpu);
            snprintf(b, sizeof b, "%u Mo", (unsigned)pr->ram_mb);
            gfx_text(&font_small, 364, ry + 20, b, th->ram);
        }
    }

    /* Right: Manual IP Keypad & Options */
    gfx_rrect(466, 60, 374, 364, 12, th->panel, 255);
    gfx_rrect_outline(466, 60, 374, 364, 12, 1, th->bdr);
    gfx_text(&font_body, 480, 86, "CONNEXION & REGLAGES", th->txt);

    /* IP display field */
    gfx_rrect(480, 98, 240, 32, 7, th->bg, 255);
    gfx_rrect_outline(480, 98, 240, 32, 7, 1, th->cpu);
    gfx_text(&font_small, 492, 119, manual_ip[0] ? manual_ip : "Auto LAN (UDP 28820)",
             manual_ip[0] ? th->txt : th->sub);
    draw_btn(728, 98, 98, 32, "Effacer", th->card, th->red, th->bdr);

    /* 4x3 Numeric IP Keypad */
    static const char *const keys[12] = {
        "1","2","3","4", "5","6","7","8", "9",".","0","OK"
    };
    for (int i = 0; i < 12; i++) {
        int c = i % 4, r = i / 4;
        int kx = 480 + c * 88, ky = 138 + r * 38;
        int is_ok = (i == 11);
        draw_btn(kx, ky, 82, 32, keys[i], is_ok ? th->gpu : th->card,
                 is_ok ? RGB(255,255,255) : th->txt, is_ok ? th->gpu : th->bdr);
    }

    /* Brightness + HOME LED Alert + Demo Mode */
    snprintf(b, sizeof b, "Luminosite : %d%%", bl_pct);
    gfx_text(&font_small, 480, 274, b, th->sub);
    draw_btn(638, 256, 88, 28, "Lum -", th->card, th->txt, th->bdr);
    draw_btn(734, 256, 92, 28, "Lum +", th->card, th->txt, th->bdr);

    draw_btn(480, 294, 346, 34, led_alert ? "Alerte LED HOME (>85% / 85C) : OUI" : "Alerte LED HOME : NON",
             led_alert ? th->cpu : th->card, led_alert ? RGB(255,255,255) : th->sub, th->bdr);
    draw_btn(480, 336, 346, 34, demo_mode ? "Mode Demo : ACTIF (clic = Desactiver)" : "Apercu Mode Demo (sans PC)",
             demo_mode ? th->amber : th->card, demo_mode ? RGB(15,18,24) : th->txt, th->bdr);

    snprintf(b, sizeof b, "GamePad IP : %s", pad_ip_str);
    gfx_text(&font_small, 480, 398, b, th->sub);
}

int main(void) {
    wup_screen();
    cfg_load();
    bl_pct = wup_backlight_level();
    if (bl_pct < 20) bl_pct = 80;

    net_setup();
    uint32_t start_us = wup_us(), last_draw_ms = 0;
    int was_touch = 0, dirty = 1;

    for (;;) {
        uint32_t now_ms = (wup_us() - start_us) / 1000u;

        /* Poll UDP telemetry & send periodic HELLO discovery */
        if (net_poll_rx(now_ms)) dirty = 1;
        if (net_ok && (last_hello_ms == 0 || now_ms - last_hello_ms >= 2000u)) {
            last_hello_ms = now_ms;
            net_send_hello();
        }
        if (demo_mode && (last_demo_ms == 0 || now_ms - last_demo_ms >= 500u)) {
            last_demo_ms = now_ms;
            tick_demo_data(now_ms / 1000u);
            dirty = 1;
        }

        /* Smart HOME LED Alert on high load / high temperature */
        int online = (have_live && (now_ms - last_rx_ms) < 4000u) || demo_mode;
        if (led_alert && online &&
            (pkt.cpu_pct >= 85 || pkt.gpu_pct >= 85 || pkt.gpu_temp_c >= 85 || pkt.cpu_temp_c >= 85)) {
            int pulse = ((now_ms / 250u) & 1u) ? 90 : 25;
            wup_home_led(pulse);
        } else {
            wup_home_led(0);
        }

        /* Input */
        unsigned p = wup_pressed();
        int tx = 0, ty = 0, down = wup_touch(&tx, &ty);
        int clicked = (down && !was_touch);
        was_touch = down;

        if (p & WUP_HOME) break;
        if (p & WUP_L) { tab = (tab + 4) % 5; dirty = 1; }
        if (p & WUP_R) { tab = (tab + 1) % 5; dirty = 1; }
        if ((p & WUP_B) && tab != 0) { tab = 0; dirty = 1; }
        if (p & WUP_Y) { theme_idx = (theme_idx + 1) % 3; cfg_save(); dirty = 1; }

        if (clicked) {
            dirty = 1;
            /* Header buttons */
            if (in_r(tx, ty, 502, 10, 82, 30)) {
                theme_idx = (theme_idx + 1) % 3; cfg_save();
            } else if (in_r(tx, ty, 592, 10, 74, 30)) {
                night_dim = !night_dim;
                wup_backlight(night_dim ? 15 : bl_pct);
            } else if (in_r(tx, ty, 742, 10, 98, 30)) {
                break;
            }
            /* Bottom tabs */
            else if (ty >= 432) {
                for (int i = 0; i < 5; i++)
                    if (in_r(tx, ty, 10 + i * 168, 439, 160, 34)) tab = i;
            }
            /* Tab-specific clicks */
            else if (tab == 0) {
                if (!online) {
                    if (in_r(tx, ty, 207, 286, 206, 44)) { demo_mode = 1; h_n = 0; last_demo_ms = 0; }
                    else if (in_r(tx, ty, 437, 286, 210, 44)) { tab = 4; }
                } else {
                    if (in_r(tx, ty, 14,  60, 408, 178)) tab = 1;      /* CPU zoom */
                    else if (in_r(tx, ty, 432, 60, 408, 178)) tab = 2; /* RAM zoom */
                    else if (in_r(tx, ty, 14, 246, 408, 178)) tab = 2; /* GPU zoom */
                    else if (in_r(tx, ty, 432, 246, 408, 178)) tab = 3;/* Disk/Net zoom */
                }
            } else if (tab == 4) {
                if (in_r(tx, ty, 728, 98, 98, 32)) {
                    size_t len = strlen(manual_ip);
                    if (len > 0) manual_ip[len - 1] = 0;
                }
                static const char kch[12] = { '1','2','3','4','5','6','7','8','9','.','0','\0' };
                for (int i = 0; i < 12; i++) {
                    int c = i % 4, r = i / 4;
                    if (in_r(tx, ty, 480 + c * 88, 138 + r * 38, 82, 32)) {
                        if (i == 11) { cfg_save(); net_send_hello(); }
                        else {
                            size_t len = strlen(manual_ip);
                            if (len < 15) { manual_ip[len] = kch[i]; manual_ip[len + 1] = 0; }
                        }
                    }
                }
                if (in_r(tx, ty, 638, 256, 88, 28)) {
                    night_dim = 0; bl_pct = bl_pct > 20 ? bl_pct - 10 : 10; wup_backlight(bl_pct);
                } else if (in_r(tx, ty, 734, 256, 92, 28)) {
                    night_dim = 0; bl_pct = bl_pct < 100 ? bl_pct + 10 : 100; wup_backlight(bl_pct);
                } else if (in_r(tx, ty, 480, 294, 346, 34)) {
                    led_alert = !led_alert; cfg_save();
                } else if (in_r(tx, ty, 480, 336, 346, 34)) {
                    demo_mode = !demo_mode;
                    if (demo_mode) { h_n = 0; last_demo_ms = 0; }
                }
            }
        }

        if (dirty || now_ms - last_draw_ms >= 500u) {
            last_draw_ms = now_ms;
            dirty = 0;
            const theme_t *th = &THEMES[theme_idx];
            gfx_fill(0, 0, GFX_W, GFX_H, th->bg);
            draw_header(th, now_ms);
            if (tab == 0)      render_tab_overview(th, now_ms);
            else if (tab == 1) render_tab_cpu(th);
            else if (tab == 2) render_tab_gpu_ram(th);
            else if (tab == 3) render_tab_disk_net(th);
            else               render_tab_procs_cfg(th);
            draw_bottom_tabs(th);
            gfx_present_all();
        }
        wup_sleep(16);
    }

    wup_home_led(0);
    if (udp_fd >= 0) close(udp_fd);
    return 0;
}
