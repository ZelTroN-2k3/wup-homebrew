/* WUP Web Radio v1.0.0 — Station Web Radio Wi-Fi autonome pour Wii U GamePad.
 *  - Decodeur MP3 fixe-point ARM9 (Helix MP3) -> 48 kHz stereo fluide (zero FPU)
 *  - Flux HTTP Icecast / Shoutcast avec redirections 30x + metadonnees ICY en direct (StreamTitle)
 *  - 16 stations verifiees (FR, Info, Electro, Jazz, Rock, Lo-Fi, Synthwave, Demoscene) + 1 station URL perso
 *  - Egaliseur spectral 16 bandes en temps reel + cretes flottantes + Mode Nuit Chevet (15%) + 3 themes */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <netdb.h>
#include <poll.h>
#include <arpa/inet.h>
#include "wup.h"
#include "fs.h"
#include "draw2d.h"
#include "mp3dec.h"

WUP_APP("WUP Web Radio");

#define CFG_PATH "/save/webradio/cfg.ini"
#define MAX_STATIONS 17
#define RING_SIZE 65536
#define RING_MASK (RING_SIZE - 1)
#define PREBUF_BYTES 12288

/* ===================== Themes ===================== */
typedef struct {
    const char *name;
    px_t bg, panel, card, card2, bdr, txt, sub, accent, accent2, ok, warn, err, pink, purple;
} theme_t;

static const theme_t THEMES[3] = {
    { "Sombre",
      RGB(10, 13, 22), RGB(18, 23, 37), RGB(25, 32, 50), RGB(35, 45, 68),
      RGB(52, 66, 96), RGB(242, 246, 252), RGB(148, 163, 184),
      RGB(14, 165, 233), RGB(56, 189, 248), RGB(16, 185, 129),
      RGB(245, 158, 11), RGB(239, 68, 68), RGB(236, 72, 153), RGB(168, 85, 247) },
    { "Clair",
      RGB(236, 241, 249), RGB(255, 255, 255), RGB(244, 247, 252), RGB(226, 234, 246),
      RGB(194, 206, 224), RGB(18, 24, 38), RGB(86, 100, 122),
      RGB(2, 132, 199), RGB(14, 165, 233), RGB(5, 150, 105),
      RGB(217, 119, 6), RGB(220, 38, 38), RGB(219, 39, 119), RGB(126, 34, 206) },
    { "OLED",
      RGB(0, 0, 0), RGB(10, 12, 18), RGB(16, 20, 30), RGB(26, 33, 48),
      RGB(42, 54, 78), RGB(244, 248, 255), RGB(138, 154, 178),
      RGB(6, 182, 212), RGB(34, 211, 238), RGB(16, 185, 129),
      RGB(245, 158, 11), RGB(248, 113, 113), RGB(244, 114, 182), RGB(192, 132, 252) },
};
static int theme_idx = 0;
static int night_mode = 0;
static int orig_bl = 80;
#define TH (THEMES[theme_idx])

/* ===================== Station Catalogue ===================== */
enum { GEN_FR = 1, GEN_ELEC = 2, GEN_LOFI = 3 };

typedef struct {
    char name[28];
    char genre[18];
    uint8_t cat;
    uint8_t r, g, b;
    char url[128];
    uint8_t fav;
} station_t;

static station_t stations[MAX_STATIONS] = {
    { "FIP (Radio France)",  "Eclectique FR", GEN_FR,   236,  72, 153, "http://icecast.radiofrance.fr/fip-midfi.mp3", 1 },
    { "France Inter",        "Generaliste",   GEN_FR,   239,  68,  68, "http://icecast.radiofrance.fr/franceinter-midfi.mp3", 0 },
    { "France Info",         "Actualites",    GEN_FR,   245, 158,  11, "http://icecast.radiofrance.fr/franceinfo-midfi.mp3", 0 },
    { "Radio Nova",          "Groove / Mix",  GEN_FR,   251, 191,  36, "http://novazz.ice.infomaniak.ch/novazz-128.mp3", 1 },
    { "Skyrock",             "Rap & RnB FR",  GEN_FR,    59, 130, 246, "http://icecast.skyrock.net/s/natio_mp3_128k", 0 },
    { "TSF Jazz",            "Jazz Live",     GEN_ELEC,  20, 184, 166, "http://tsfjazz.ice.infomaniak.ch/tsfjazz-high.mp3", 0 },
    { "FIP Electro",         "Electro FR",    GEN_ELEC,  14, 165, 233, "http://icecast.radiofrance.fr/fipelectro-midfi.mp3", 1 },
    { "FIP Rock",            "Rock Inde",     GEN_ELEC, 239,  68,  68, "http://icecast.radiofrance.fr/fiprock-midfi.mp3", 0 },
    { "FIP Jazz",            "Jazz / Soul",   GEN_ELEC, 245, 158,  11, "http://icecast.radiofrance.fr/fipjazz-midfi.mp3", 0 },
    { "SomaFM DEF CON",      "Hacker Electro",GEN_ELEC, 168,  85, 247, "http://ice1.somafm.com/defcon-128-mp3", 0 },
    { "SomaFM Groove Salad", "Chill / Lo-Fi", GEN_LOFI,  16, 185, 129, "http://ice1.somafm.com/groovesalad-128-mp3", 1 },
    { "SomaFM Vaporwaves",   "Synthwave",     GEN_LOFI, 236,  72, 153, "http://ice1.somafm.com/vaporwaves-128-mp3", 1 },
    { "SomaFM SpaceStation", "Ambient Space", GEN_LOFI,  56, 189, 248, "http://ice1.somafm.com/spacestation-128-mp3", 0 },
    { "SomaFM Drone Zone",   "Deep Ambient",  GEN_LOFI,  99, 102, 241, "http://ice1.somafm.com/dronezone-128-mp3", 0 },
    { "SomaFM Lush",         "Dream Pop",     GEN_LOFI, 168,  85, 247, "http://ice1.somafm.com/lush-128-mp3", 0 },
    { "Nectarine Radio",     "Demoscene 8b",  GEN_LOFI,  20, 184, 166, "http://necta.burn.net:8000/nectarine", 0 },
    { "Ma Radio Perso",      "URL Custom",    GEN_FR,    56, 189, 248, "http://ice1.somafm.com/groovesalad-128-mp3", 0 },
};

/* ===================== Ring Buffer & Player State ===================== */
enum { PL_STOP = 0, PL_CONN, PL_BUF, PL_PLAY, PL_ERR, PL_OFFLINE };

static uint8_t mp3_ring[RING_SIZE];
static volatile uint32_t ring_w = 0, ring_r = 0;
static volatile uint32_t stream_gen = 1;

static int radio_lock = -1;
static int net_tid = -1, dec_tid = -1;
static volatile int app_quit = 0;
static volatile int net_ok = 0;
static volatile int want_play = 1;
static volatile int active_station = 0;
static volatile int play_state = PL_CONN;
static volatile int soft_vol = 90; /* 0..100 */
static volatile int cur_bitrate = 128;
static volatile int cur_samprate = 44100;
static volatile int cur_chans = 2;

static char now_playing[96] = "Connexion au flux audio...";
static char status_detail[64] = "";
static char pad_ip_str[24] = "Hors ligne";

/* 16-band live equalizer state (0..100) */
static volatile uint8_t eq_live[16];
static uint8_t eq_disp[16];
static uint8_t eq_peak[16];
static uint8_t eq_hold[16];

static uint32_t ring_avail(void) { return (ring_w - ring_r) & RING_MASK; }
static uint32_t ring_free(void)  { return (RING_SIZE - 1u) - ring_avail(); }

static void ring_push(const uint8_t *src, uint32_t n) {
    uint32_t w = ring_w;
    for (uint32_t i = 0; i < n; i++) {
        mp3_ring[w] = src[i];
        w = (w + 1u) & RING_MASK;
    }
    ring_w = w;
}

static uint32_t ring_pop(uint8_t *dst, uint32_t max_n) {
    uint32_t avail = ring_avail();
    if (max_n > avail) max_n = avail;
    uint32_t r = ring_r;
    for (uint32_t i = 0; i < max_n; i++) {
        dst[i] = mp3_ring[r];
        r = (r + 1u) & RING_MASK;
    }
    ring_r = r;
    return max_n;
}

/* ===================== Persistent Config ===================== */
static void cfg_save(void) {
    if (!wup_fs_ok()) return;
    lfs_mkdir(&fs_lfs, "/save");
    lfs_mkdir(&fs_lfs, "/save/webradio");
    char out[512];
    uint32_t fav_mask = 0;
    for (int i = 0; i < MAX_STATIONS; i++) if (stations[i].fav) fav_mask |= (1u << i);
    int n = snprintf(out, sizeof out, "theme=%d\nstation=%d\nvol=%d\nfav=%u\ncustom_url=%s\n",
                     theme_idx, (int)active_station, (int)soft_vol, (unsigned)fav_mask, stations[16].url);
    if (n > 0) fs_write(CFG_PATH, out, (uint32_t)n);
}

static void cfg_load(void) {
    if (!wup_fs_ok()) return;
    char buf[512];
    int n = fs_read(CFG_PATH, 0, buf, sizeof buf - 1);
    if (n <= 0) return;
    buf[n] = 0;
    char *line = buf;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        size_t l = strlen(line);
        if (l > 0 && line[l - 1] == '\r') line[l - 1] = 0;
        char *eq = strchr(line, '=');
        if (eq) {
            *eq = 0;
            if (!strcmp(line, "theme")) { int v = atoi(eq + 1); if (v >= 0 && v < 3) theme_idx = v; }
            else if (!strcmp(line, "station")) { int v = atoi(eq + 1); if (v >= 0 && v < MAX_STATIONS) active_station = v; }
            else if (!strcmp(line, "vol")) { int v = atoi(eq + 1); if (v >= 10 && v <= 100) soft_vol = v; }
            else if (!strcmp(line, "fav")) {
                unsigned fm = (unsigned)strtoul(eq + 1, NULL, 10);
                for (int i = 0; i < MAX_STATIONS; i++) stations[i].fav = (fm >> i) & 1u;
            } else if (!strcmp(line, "custom_url") && eq[1]) {
                snprintf(stations[16].url, sizeof stations[16].url, "%s", eq + 1);
            }
        }
        line = nl ? nl + 1 : NULL;
    }
}

/* ===================== HTTP Icecast/Shoutcast Stream Thread ===================== */
static int parse_url(const char *url, char *host, int hsz, int *port, char *path, int psz) {
    const char *p = url;
    if (!strncmp(p, "http://", 7)) p += 7;
    else if (!strncmp(p, "https://", 8)) return -1;
    const char *sl = strchr(p, '/');
    const char *cl = strchr(p, ':');
    *port = 80;
    int hlen = sl ? (int)(sl - p) : (int)strlen(p);
    if (cl && (!sl || cl < sl)) {
        *port = atoi(cl + 1);
        hlen = (int)(cl - p);
    }
    if (hlen <= 0 || hlen >= hsz) return -1;
    memcpy(host, p, (size_t)hlen); host[hlen] = 0;
    snprintf(path, (size_t)psz, "%s", sl ? sl : "/");
    return 0;
}

static int tcp_connect_ms(const char *host, int port, int timeout_ms, uint32_t my_gen) {
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    char pstr[12]; snprintf(pstr, sizeof pstr, "%d", port);
    if (getaddrinfo(host, pstr, &hints, &res) != 0 || !res) return -1;

    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) { freeaddrinfo(res); return -1; }
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);

    int r = connect(fd, res->ai_addr, res->ai_addrlen);
    freeaddrinfo(res);
    if (r < 0 && errno != EINPROGRESS) { close(fd); return -1; }
    if (r < 0) {
        int waited = 0;
        while (waited < timeout_ms && !app_quit && stream_gen == my_gen) {
            struct pollfd pfd = { .fd = fd, .events = POLLOUT, .revents = 0 };
            int pr = poll(&pfd, 1, 100);
            if (pr > 0 && (pfd.revents & POLLOUT)) {
                int err = 0; socklen_t el = sizeof err;
                if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) == 0 && err == 0) {
                    if (fl >= 0) fcntl(fd, F_SETFL, fl);
                    return fd;
                }
                close(fd); return -1;
            }
            waited += 100;
        }
        close(fd); return -1;
    }
    if (fl >= 0) fcntl(fd, F_SETFL, fl);
    return fd;
}

static void parse_icy_title(const char *meta) {
    const char *p = strstr(meta, "StreamTitle='");
    if (!p) return;
    p += 13;
    const char *end = strstr(p, "';");
    if (!end) end = strchr(p, '\'');
    if (!end || end <= p) return;
    char tmp[96];
    int n = (int)(end - p);
    if (n >= (int)sizeof tmp) n = (int)sizeof tmp - 1;
    int o = 0;
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)p[i];
        tmp[o++] = (c >= 32 && c <= 126) ? (char)c : ' ';
    }
    tmp[o] = 0;
    if (o > 0) {
        wup_sem_wait(radio_lock, -1);
        snprintf(now_playing, sizeof now_playing, "%s", tmp);
        wup_sem_signal(radio_lock);
    }
}

static void net_thread_fn(void *arg) {
    (void)arg;
    if (wup_net_init() != 0) {
        net_ok = 0;
        play_state = PL_OFFLINE;
        wup_sem_wait(radio_lock, -1);
        snprintf(now_playing, sizeof now_playing, "Mode Apercu (connectez le Wi-Fi dans le Homebrew Menu)");
        wup_sem_signal(radio_lock);
        return;
    }
    net_ok = 1;
    uint32_t ip = wup_net_ip();
    if (ip) snprintf(pad_ip_str, sizeof pad_ip_str, "%u.%u.%u.%u",
                     (unsigned)(ip & 255), (unsigned)((ip >> 8) & 255),
                     (unsigned)((ip >> 16) & 255), (unsigned)((ip >> 24) & 255));

    static uint8_t rxbuf[2048];
    static char hdr[1536];
    static char meta_buf[512];

    while (!app_quit) {
        if (!want_play) {
            play_state = PL_STOP;
            wup_thread_sleep(80);
            continue;
        }
        uint32_t my_gen = stream_gen;
        int st_idx = active_station;
        char url[160];
        wup_sem_wait(radio_lock, -1);
        snprintf(url, sizeof url, "%s", stations[st_idx].url);
        snprintf(now_playing, sizeof now_playing, "Connexion a %s...", stations[st_idx].name);
        status_detail[0] = 0;
        wup_sem_signal(radio_lock);

        ring_r = ring_w = 0;
        play_state = PL_CONN;

        int fd = -1;
        int metaint = 0;
        int body_start = 0, hdr_len = 0;

        for (int hop = 0; hop < 4 && !app_quit && stream_gen == my_gen; hop++) {
            char host[80], path[128];
            int port = 80;
            if (parse_url(url, host, sizeof host, &port, path, sizeof path) != 0) {
                wup_sem_wait(radio_lock, -1);
                snprintf(now_playing, sizeof now_playing, "URL http:// MP3 requise (hors HTTPS)");
                wup_sem_signal(radio_lock);
                break;
            }
            fd = tcp_connect_ms(host, port, 5000, my_gen);
            if (fd < 0) break;

            char req[320];
            int rl = snprintf(req, sizeof req,
                              "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: WUPWebRadio/1.0\r\n"
                              "Icy-MetaData: 1\r\nAccept: */*\r\nConnection: close\r\n\r\n",
                              path, host);
            send(fd, req, (size_t)rl, 0);

            /* Read HTTP / ICY response headers */
            hdr_len = 0; body_start = 0;
            while (hdr_len < (int)sizeof(hdr) - 1 && !app_quit && stream_gen == my_gen) {
                struct pollfd pfd = { .fd = fd, .events = POLLIN, .revents = 0 };
                if (poll(&pfd, 1, 250) <= 0) {
                    if (hdr_len > 0) continue;
                    break;
                }
                int r = recv(fd, hdr + hdr_len, (size_t)(sizeof(hdr) - 1 - hdr_len), 0);
                if (r <= 0) break;
                hdr_len += r; hdr[hdr_len] = 0;
                char *sep = strstr(hdr, "\r\n\r\n");
                if (sep) { body_start = (int)(sep - hdr) + 4; break; }
            }
            if (body_start <= 0) { close(fd); fd = -1; break; }

            /* Check HTTP status / redirect */
            int status = 200;
            const char *sp = strchr(hdr, ' ');
            if (sp) status = atoi(sp + 1);
            if (status >= 300 && status < 400) {
                const char *loc = strstr(hdr, "Location:");
                if (!loc) loc = strstr(hdr, "location:");
                if (loc) {
                    loc += 9;
                    while (*loc == ' ') loc++;
                    const char *eol = strstr(loc, "\r\n");
                    if (eol && eol - loc < (int)sizeof url) {
                        memcpy(url, loc, (size_t)(eol - loc));
                        url[eol - loc] = 0;
                        close(fd); fd = -1;
                        continue;
                    }
                }
                close(fd); fd = -1; break;
            }
            if (status != 200) { close(fd); fd = -1; break; }

            /* Parse icy-metaint and icy-br */
            metaint = 0;
            for (char *p = hdr; p < hdr + body_start; ) {
                char *eol = strstr(p, "\r\n");
                if (!eol) break;
                if (!strncasecmp(p, "icy-metaint:", 12)) metaint = atoi(p + 12);
                else if (!strncasecmp(p, "icy-br:", 7)) { int b = atoi(p + 7); if (b > 0) cur_bitrate = b; }
                p = eol + 2;
            }
            break;
        }

        if (fd < 0) {
            if (!app_quit && stream_gen == my_gen && want_play) {
                play_state = PL_ERR;
                wup_sem_wait(radio_lock, -1);
                snprintf(now_playing, sizeof now_playing, "Flux indisponible - nouvel essai dans 4 s...");
                wup_sem_signal(radio_lock);
                for (int w = 0; w < 40 && !app_quit && stream_gen == my_gen && want_play; w++) wup_thread_sleep(100);
            }
            continue;
        }

        play_state = PL_BUF;
        wup_sem_wait(radio_lock, -1);
        snprintf(now_playing, sizeof now_playing, "%s - En direct (%d kbps)", stations[st_idx].name, (int)cur_bitrate);
        wup_sem_signal(radio_lock);

        int until_meta = metaint;
        int meta_rem = 0, meta_pos = 0;

        /* Process any trailing MP3 bytes already received after header */
        int extra = hdr_len - body_start;
        const uint8_t *ep = (const uint8_t *)(hdr + body_start);

        while (!app_quit && want_play && stream_gen == my_gen) {
            const uint8_t *src = NULL;
            int n = 0;
            if (extra > 0) {
                src = ep; n = extra; extra = 0;
            } else {
                if (ring_free() < 2048) { wup_thread_sleep(12); continue; }
                struct pollfd pfd = { .fd = fd, .events = POLLIN, .revents = 0 };
                int pr = poll(&pfd, 1, 250);
                if (pr == 0) continue;
                if (pr < 0) break;
                n = recv(fd, rxbuf, sizeof rxbuf, 0);
                if (n <= 0) break;
                src = rxbuf;
            }

            if (metaint <= 0) {
                while (ring_free() < (uint32_t)n && !app_quit && want_play && stream_gen == my_gen) wup_thread_sleep(8);
                if (stream_gen != my_gen || !want_play) break;
                ring_push(src, (uint32_t)n);
            } else {
                int i = 0;
                while (i < n && !app_quit && want_play && stream_gen == my_gen) {
                    if (meta_rem > 0) {
                        int take = n - i;
                        if (take > meta_rem) take = meta_rem;
                        for (int k = 0; k < take; k++) {
                            if (meta_pos < (int)sizeof(meta_buf) - 1) meta_buf[meta_pos++] = (char)src[i + k];
                        }
                        i += take; meta_rem -= take;
                        if (meta_rem == 0) {
                            meta_buf[meta_pos] = 0;
                            parse_icy_title(meta_buf);
                            until_meta = metaint;
                        }
                    } else if (until_meta == 0) {
                        meta_rem = (int)src[i++] * 16;
                        meta_pos = 0;
                        if (meta_rem == 0) until_meta = metaint;
                    } else {
                        int take = n - i;
                        if (take > until_meta) take = until_meta;
                        while (ring_free() < (uint32_t)take && !app_quit && want_play && stream_gen == my_gen) wup_thread_sleep(8);
                        if (stream_gen != my_gen || !want_play) break;
                        ring_push(src + i, (uint32_t)take);
                        i += take; until_meta -= take;
                    }
                }
            }
        }
        close(fd);
    }
}

/* ===================== Fixed-Point Helix MP3 Decoder + 48 kHz Resampler Thread ===================== */
static void update_eq_from_pcm(const int16_t *pcm, int frames) {
    /* Fast 16-band energy analyzer (zero FPU: simple multi-scale running differences) */
    if (frames < 128) return;
    int32_t e[16];
    memset(e, 0, sizeof e);

    int32_t lp1 = 0, lp2 = 0, lp3 = 0, prev = 0;
    int step = frames / 16;
    for (int i = 0; i < frames; i += 2) {
        int32_t s = ((int32_t)pcm[i * 2] + (int32_t)pcm[i * 2 + 1]) >> 1;
        lp1 += (s - lp1) >> 4;        /* Deep sub-bass */
        lp2 += (s - lp2) >> 2;        /* Mid-bass */
        lp3 += (s - lp3) >> 1;        /* Mids */
        int32_t hi = s - prev; prev = s;

        int b = i / step;
        if (b > 15) b = 15;
        int32_t val;
        if (b < 4)       val = lp1 < 0 ? -lp1 : lp1;
        else if (b < 8)  val = (lp2 - lp1);
        else if (b < 12) val = (lp3 - lp2);
        else             val = hi;
        if (val < 0) val = -val;
        e[b] += val;
    }
    for (int b = 0; b < 16; b++) {
        int32_t avg = (e[b] / (step / 2 + 1));
        int scale = (b < 4) ? 140 : (b < 8) ? 110 : (b < 12) ? 95 : 80;
        int pct = (int)((avg * 100) / (scale * 90));
        if (pct > 100) pct = 100;
        eq_live[b] = (uint8_t)pct;
    }
}

static void dec_thread_fn(void *arg) {
    (void)arg;
    HMP3Decoder dec = MP3InitDecoder();
    if (!dec) return;
    int aud_open = (wup_audio_open() == 0);

    static uint8_t inbuf[4096];
    static int16_t pcm_in[MAX_NGRAN * MAX_NCHAN * MAX_NSAMP];
    static int16_t pcm_out[1400 * 2];

    int in_len = 0;
    uint32_t cur_gen = 0;
    int primed = 0;
    uint32_t rs_phase = 0;
    int16_t prev_l = 0, prev_r = 0;

    while (!app_quit) {
        if (!want_play || !net_ok) {
            in_len = 0; primed = 0;
            for (int b = 0; b < 16; b++) eq_live[b] = 0;
            wup_thread_sleep(30);
            continue;
        }
        if (cur_gen != stream_gen) {
            cur_gen = stream_gen;
            in_len = 0; primed = 0; rs_phase = 0;
            MP3FreeDecoder(dec);
            dec = MP3InitDecoder();
            if (!dec) break;
        }
        if (!primed) {
            if (ring_avail() < PREBUF_BYTES) {
                wup_thread_sleep(20);
                continue;
            }
            primed = 1;
            play_state = PL_PLAY;
        }

        /* Refill local linear buffer from ring */
        if (in_len < (int)sizeof(inbuf) - 512) {
            uint32_t got = ring_pop(inbuf + in_len, (uint32_t)(sizeof(inbuf) - (size_t)in_len));
            in_len += (int)got;
        }
        if (in_len < MAINBUF_SIZE) {
            if (ring_avail() == 0) {
                play_state = PL_BUF;
                primed = 0;
            }
            wup_thread_sleep(10);
            continue;
        }

        int off = MP3FindSyncWord(inbuf, in_len);
        if (off < 0) {
            in_len = 0;
            continue;
        }
        if (off > 0) {
            memmove(inbuf, inbuf + off, (size_t)(in_len - off));
            in_len -= off;
        }

        unsigned char *ptr = inbuf;
        int left = in_len;
        int err = MP3Decode(dec, &ptr, &left, pcm_in, 0);
        int consumed = in_len - left;
        if (consumed > 0 && consumed <= in_len) {
            memmove(inbuf, inbuf + consumed, (size_t)left);
            in_len = left;
        } else if (err != ERR_MP3_NONE) {
            if (in_len > 2) { memmove(inbuf, inbuf + 2, (size_t)(in_len - 2)); in_len -= 2; }
            else in_len = 0;
            continue;
        }

        if (err != ERR_MP3_NONE) continue;

        MP3FrameInfo fi;
        MP3GetLastFrameInfo(dec, &fi);
        if (fi.outputSamps <= 0 || fi.samprate <= 0 || fi.nChans <= 0) continue;

        cur_samprate = fi.samprate;
        cur_chans = fi.nChans;
        if (fi.bitrate > 0) cur_bitrate = fi.bitrate / 1000;

        int in_frames = fi.outputSamps / fi.nChans;
        int vol = soft_vol;
        int out_frames = 0;

        if (fi.samprate == 48000 && fi.nChans == 2) {
            out_frames = in_frames < 1400 ? in_frames : 1400;
            for (int i = 0; i < out_frames; i++) {
                pcm_out[i * 2]     = (int16_t)(((int32_t)pcm_in[i * 2]     * vol) / 100);
                pcm_out[i * 2 + 1] = (int16_t)(((int32_t)pcm_in[i * 2 + 1] * vol) / 100);
            }
        } else {
            uint32_t step = (uint32_t)(((uint64_t)(uint32_t)fi.samprate << 16) / 48000u);
            while (out_frames < 1400) {
                uint32_t idx = rs_phase >> 16;
                if ((int)idx >= in_frames) {
                    rs_phase -= ((uint32_t)in_frames << 16);
                    break;
                }
                uint32_t frac = rs_phase & 0xFFFFu;
                int16_t l0 = (idx == 0) ? prev_l : pcm_in[(idx - 1) * fi.nChans];
                int16_t r0 = (idx == 0) ? prev_r : pcm_in[(idx - 1) * fi.nChans + (fi.nChans == 2 ? 1 : 0)];
                int16_t l1 = pcm_in[idx * fi.nChans];
                int16_t r1 = pcm_in[idx * fi.nChans + (fi.nChans == 2 ? 1 : 0)];

                int32_t l = l0 + (int32_t)(((int64_t)(l1 - l0) * frac) >> 16);
                int32_t r = r0 + (int32_t)(((int64_t)(r1 - r0) * frac) >> 16);
                pcm_out[out_frames * 2]     = (int16_t)((l * vol) / 100);
                pcm_out[out_frames * 2 + 1] = (int16_t)((r * vol) / 100);
                out_frames++;
                rs_phase += step;
            }
            prev_l = pcm_in[(in_frames - 1) * fi.nChans];
            prev_r = pcm_in[(in_frames - 1) * fi.nChans + (fi.nChans == 2 ? 1 : 0)];
        }

        update_eq_from_pcm(pcm_out, out_frames);

        if (aud_open && out_frames > 0) {
            int sent = 0;
            while (sent < out_frames && !app_quit && want_play && stream_gen == cur_gen) {
                int took = wup_audio_queue(pcm_out + sent * 2, out_frames - sent);
                sent += took;
                if (sent < out_frames) wup_thread_sleep(4);
            }
        }
    }

    if (aud_open) wup_audio_close();
    if (dec) MP3FreeDecoder(dec);
}

/* ===================== Helpers UI & Touch Keyboard ===================== */
static int in_r(int tx, int ty, int x, int y, int w, int h) {
    return tx >= x && tx < x + w && ty >= y && ty < y + h;
}

static void draw_btn(int x, int y, int w, int h, const char *lbl, px_t bg, px_t fg, int act) {
    gfx_rrect(x, y, w, h, 8, bg, 256);
    gfx_rrect_outline(x, y, w, h, 8, act ? 2 : 1, act ? TH.accent2 : gfx_mix(bg, TH.txt, 46));
    gfx_text_c(&font_small, x + w / 2, y + h / 2 + 5, lbl, fg);
}

static void draw_trunc(const font_t *f, int x, int y, int max_w, const char *s, px_t c) {
    if (gfx_text_w(f, s) <= max_w) { gfx_text(f, x, y, s, c); return; }
    char buf[120]; int n = (int)strlen(s);
    if (n > 115) n = 115;
    memcpy(buf, s, (size_t)n); buf[n] = 0;
    while (n > 3) {
        buf[n] = 0; buf[n - 1] = '.'; buf[n - 2] = '.';
        if (gfx_text_w(f, buf) <= max_w) break;
        n--;
    }
    gfx_text(f, x, y, buf, c);
}

/* Filtered station view */
static int cat_filter = 0; /* 0: Toutes, 1: FR, 2: Electro/Jazz, 3: Lo-Fi/Retro */
static int list_map[MAX_STATIONS];
static int list_cnt = 0, list_scroll = 0;

static void rebuild_list(void) {
    list_cnt = 0;
    for (int i = 0; i < MAX_STATIONS; i++) {
        if (cat_filter == 0 || stations[i].cat == cat_filter || i == 16)
            list_map[list_cnt++] = i;
    }
    if (list_scroll > list_cnt - 7) list_scroll = list_cnt > 7 ? list_cnt - 7 : 0;
    if (list_scroll < 0) list_scroll = 0;
}

static void tune_station(int idx) {
    if (idx < 0 || idx >= MAX_STATIONS) return;
    active_station = idx;
    want_play = 1;
    stream_gen++;
    cfg_save();
}

/* Touch Keyboard Modal for Custom Radio URL */
static int kbd_open = 0, kbd_shift = 0;
static char kbd_buf[128];
static const char *KBD_LO[4] = { "1234567890-_", "azertyuiop./", "qsdfghjklm:@", "wxcvbn?!+&# " };
static const char *KBD_HI[4] = { "1234567890-_", "AZERTYUIOP./", "QSDFGHJKLM:@", "WXCVBN?!+&# " };

static void draw_kbd_modal(void) {
    gfx_fill_a(0, 0, GFX_W, GFX_H, RGB(0, 0, 0), 185);
    int mx = 52, my = 54, mw = 750, mh = 372;
    gfx_rrect(mx, my, mw, mh, 16, TH.panel, 256);
    gfx_rrect_outline(mx, my, mw, mh, 16, 2, TH.pink);
    gfx_text(&font_body, mx + 22, my + 32, "URL Flux MP3 Icecast / Shoutcast (http://...)", TH.pink);

    gfx_rrect(mx + 20, my + 46, mw - 40, 40, 8, TH.bg, 256);
    gfx_rrect_outline(mx + 20, my + 46, mw - 40, 40, 8, 1, TH.bdr);
    char d[132]; snprintf(d, sizeof d, "%s_", kbd_buf);
    draw_trunc(&font_body, mx + 32, my + 72, mw - 64, d, TH.txt);

    const char **rows = kbd_shift ? KBD_HI : KBD_LO;
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 12; c++) {
            char ch[4] = { rows[r][c], 0, 0, 0 };
            if (ch[0] == ' ') strcpy(ch, "ESP");
            draw_btn(mx + 20 + c * 59, my + 100 + r * 52, 54, 44, ch, TH.card, TH.txt, 0);
        }
    }
    draw_btn(mx + 20,  my + 314, 110, 42, kbd_shift ? "MAJ: ON" : "maj: off", kbd_shift ? TH.accent : TH.card2, TH.txt, kbd_shift);
    draw_btn(mx + 140, my + 314, 130, 42, "Effacer <-", TH.warn, RGB(12, 16, 24), 0);
    draw_btn(mx + 280, my + 314, 110, 42, "Vider", TH.card2, TH.err, 0);
    draw_btn(mx + 470, my + 314, 120, 42, "Annuler (B)", TH.card2, TH.sub, 0);
    draw_btn(mx + 600, my + 314, 130, 42, "Ecouter (A)", TH.ok, RGB(255, 255, 255), 1);
}

static void handle_kbd_input(unsigned p, int clicked, int tx, int ty) {
    int mx = 52, my = 54;
    if (p & WUP_B) { kbd_open = 0; return; }
    if (p & WUP_A) {
        if (kbd_buf[0]) {
            wup_sem_wait(radio_lock, -1);
            snprintf(stations[16].url, sizeof stations[16].url, "%s", kbd_buf);
            wup_sem_signal(radio_lock);
            tune_station(16);
        }
        kbd_open = 0; return;
    }
    if (!clicked) return;
    const char **rows = kbd_shift ? KBD_HI : KBD_LO;
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 12; c++) {
            if (in_r(tx, ty, mx + 20 + c * 59, my + 100 + r * 52, 54, 44)) {
                int l = (int)strlen(kbd_buf);
                if (l + 1 < (int)sizeof kbd_buf) { kbd_buf[l] = rows[r][c]; kbd_buf[l + 1] = 0; }
                return;
            }
        }
    }
    if (in_r(tx, ty, mx + 20, my + 314, 110, 42)) kbd_shift = !kbd_shift;
    else if (in_r(tx, ty, mx + 140, my + 314, 130, 42)) { int l = (int)strlen(kbd_buf); if (l > 0) kbd_buf[l - 1] = 0; }
    else if (in_r(tx, ty, mx + 280, my + 314, 110, 42)) kbd_buf[0] = 0;
    else if (in_r(tx, ty, mx + 470, my + 314, 120, 42)) kbd_open = 0;
    else if (in_r(tx, ty, mx + 600, my + 314, 130, 42)) {
        if (kbd_buf[0]) {
            wup_sem_wait(radio_lock, -1);
            snprintf(stations[16].url, sizeof stations[16].url, "%s", kbd_buf);
            wup_sem_signal(radio_lock);
            tune_station(16);
        }
        kbd_open = 0;
    }
}

/* ===================== Drawing: Header, Equalizer, Tuner, List, Night Mode ===================== */
static void update_eq_anim(uint32_t up_ms) {
    int st = play_state;
    for (int i = 0; i < 16; i++) {
        uint8_t tgt = 0;
        if (st == PL_PLAY) {
            tgt = eq_live[i];
        } else if (st == PL_OFFLINE) {
            /* Gentle demo wave in emulator / offline preview */
            int ph = (int)((up_ms / 45u + (uint32_t)i * 7u) % 32u);
            int tri = ph < 16 ? ph : 31 - ph;
            tgt = (uint8_t)(16 + tri * 4 + ((i * 11) % 20));
        }
        if (tgt > eq_disp[i]) eq_disp[i] = (uint8_t)(eq_disp[i] + (tgt - eq_disp[i] + 1) / 2);
        else if (eq_disp[i] > 3) eq_disp[i] -= 3;
        else eq_disp[i] = 0;

        if (eq_disp[i] >= eq_peak[i]) { eq_peak[i] = eq_disp[i]; eq_hold[i] = 10; }
        else if (eq_hold[i] > 0) eq_hold[i]--;
        else if (eq_peak[i] > 2) eq_peak[i] -= 2;
    }
}

static void draw_equalizer(int x, int y, int w, int h, int dim_red) {
    gfx_rrect(x, y, w, h, 10, dim_red ? RGB(14, 4, 4) : TH.bg, 256);
    gfx_rrect_outline(x, y, w, h, 10, 1, dim_red ? RGB(54, 18, 18) : TH.bdr);

    /* Subtle horizontal grid lines */
    for (int g = 1; g <= 3; g++)
        gfx_fill(x + 6, y + (h * g) / 4, w - 12, 1, dim_red ? RGB(30, 10, 10) : TH.panel);

    int bw = (w - 22 - 15 * 6) / 16;
    if (bw < 10) bw = 10;
    int max_h = h - 18;
    for (int i = 0; i < 16; i++) {
        int bx = x + 11 + i * (bw + 6);
        int bh = (eq_disp[i] * max_h) / 100;
        int ph = (eq_peak[i] * max_h) / 100;
        px_t col;
        if (dim_red) col = RGB(190, 48, 42);
        else if (i < 5) col = TH.accent;
        else if (i < 10) col = TH.purple;
        else if (i < 13) col = TH.pink;
        else col = TH.warn;

        if (bh > 2) gfx_rrect(bx, y + h - 8 - bh, bw, bh, 3, col, 256);
        if (ph > 3) gfx_fill(bx, y + h - 10 - ph, bw, 2, dim_red ? RGB(240, 90, 80) : RGB(245, 248, 255));
    }
}

static void render_night_dock(void) {
    gfx_fill(0, 0, GFX_W, GFX_H, RGB(4, 0, 0));
    px_t r_hi = RGB(235, 68, 58), r_md = RGB(165, 52, 46), r_bd = RGB(56, 18, 18);

    /* Giant Dock Clock */
    time_t now_t = time(NULL);
    struct tm *tm = localtime(&now_t);
    char clk[16] = "22:30";
    if (wup_time_known() && tm) snprintf(clk, sizeof clk, "%02d:%02d", tm->tm_hour, tm->tm_min);
    gfx_text_c(&font_big, GFX_W / 2, 108, clk, r_hi);

    station_t *s = &stations[active_station];
    gfx_text_c(&font_title, GFX_W / 2, 166, s->name, r_hi);
    char np[96];
    wup_sem_wait(radio_lock, -1); snprintf(np, sizeof np, "%s", now_playing); wup_sem_signal(radio_lock);
    gfx_text_c(&font_small, GFX_W / 2, 196, np, r_md);

    draw_equalizer(110, 224, 634, 136, 1);

    /* Bottom soft controls */
    gfx_rrect(110, 386, 190, 48, 10, RGB(18, 6, 6), 256);
    gfx_rrect_outline(110, 386, 190, 48, 10, 1, r_bd);
    gfx_text_c(&font_small, 205, 415, "|< Prec. (L)", r_md);

    gfx_rrect(322, 386, 210, 48, 10, RGB(34, 10, 10), 256);
    gfx_rrect_outline(322, 386, 210, 48, 10, 1, r_hi);
    gfx_text_c(&font_small, 427, 415, want_play ? "Pause (A)" : "Lecture (A)", r_hi);

    gfx_rrect(554, 386, 190, 48, 10, RGB(18, 6, 6), 256);
    gfx_rrect_outline(554, 386, 190, 48, 10, 1, r_bd);
    gfx_text_c(&font_small, 649, 415, "Mode Jour (N)", r_md);
}

static void render_main_ui(void) {
    /* Header */
    gfx_fill(0, 0, GFX_W, 50, TH.panel);
    gfx_fill(0, 49, GFX_W, 1, TH.bdr);

    gfx_rrect(12, 7, 36, 36, 9, TH.pink, 256);
    gfx_rrect(18, 17, 24, 18, 4, RGB(255, 255, 255), 256);
    d2_disc(35, 26, 4, TH.pink, 256);
    gfx_fill(21, 21, 9, 2, TH.pink); gfx_fill(21, 26, 9, 2, TH.pink); gfx_fill(21, 31, 9, 2, TH.pink);
    gfx_text(&font_body, 56, 31, "WUP Web Radio", TH.txt);

    const char *cats[4] = { "Toutes", "FR & Info", "Electro/Jazz", "Lo-Fi/Retro" };
    for (int i = 0; i < 4; i++) {
        int bx = 216 + i * 112;
        draw_btn(bx, 7, 106, 36, cats[i], cat_filter == i ? TH.accent : TH.card,
                 cat_filter == i ? RGB(255, 255, 255) : TH.sub, cat_filter == i);
    }
    draw_btn(670, 9, 76, 32, "+ URL", TH.purple, RGB(255, 255, 255), 0);
    draw_btn(752, 9, 90, 32, "Nuit (N)", TH.card2, TH.txt, 0);

    /* Left Card: Live Radio Tuner + Equalizer + Transport */
    gfx_rrect(14, 60, 454, 382, 12, TH.panel, 256);
    gfx_rrect_outline(14, 60, 454, 382, 12, 1, TH.bdr);

    station_t *s = &stations[active_station];
    px_t sc = RGB(s->r, s->g, s->b);
    int st = play_state;

    /* Status pill top-right of tuner */
    const char *st_lbl = st == PL_PLAY ? "EN DIRECT" : st == PL_BUF ? "BUFFER..." : st == PL_CONN ? "CONNEXION"
                       : st == PL_STOP ? "PAUSE" : st == PL_OFFLINE ? "APERCU" : "ERREUR";
    px_t st_col = st == PL_PLAY ? TH.ok : (st == PL_ERR ? TH.err : (st == PL_OFFLINE ? TH.purple : TH.warn));
    gfx_rrect(362, 72, 92, 24, 6, gfx_mix(TH.bg, st_col, 55), 256);
    gfx_text_c(&font_small, 408, 89, st_lbl, st_col);

    /* Station badge & name */
    gfx_rrect(28, 72, 118, 24, 6, gfx_mix(TH.bg, sc, 55), 256);
    gfx_text_c(&font_small, 87, 89, s->genre, sc);
    draw_trunc(&font_title, 28, 128, 424, s->name, TH.txt);

    /* Live ICY Now Playing box */
    gfx_rrect(28, 140, 426, 34, 8, TH.card, 256);
    gfx_rrect_outline(28, 140, 426, 34, 8, 1, TH.bdr);
    char np[96];
    wup_sem_wait(radio_lock, -1); snprintf(np, sizeof np, "%s", now_playing); wup_sem_signal(radio_lock);
    draw_trunc(&font_small, 38, 162, 406, np, TH.accent2);

    /* Stream technical info + buffer bar */
    char tech[64];
    snprintf(tech, sizeof tech, "MP3 %d kbps | %d Hz | Buf", (int)cur_bitrate, (int)cur_samprate);
    gfx_text(&font_small, 28, 194, tech, TH.sub);
    int bpct = (int)((ring_avail() * 100u) / RING_SIZE);
    if (st == PL_OFFLINE) bpct = 78;
    gfx_rrect(322, 184, 132, 10, 4, TH.bg, 256);
    if (bpct > 2) gfx_rrect(322, 184, (132 * bpct) / 100, 10, 4, st_col, 256);

    /* 16-Band Live Spectrum Equalizer */
    draw_equalizer(28, 206, 426, 128, 0);

    /* Transport Controls */
    draw_btn(28,  346, 92,  42, "|< Prec.", TH.card2, TH.txt, 0);
    draw_btn(128, 346, 144, 42, want_play ? "PAUSE (A)" : "LECTURE (A)",
             want_play ? TH.pink : TH.ok, RGB(255, 255, 255), 1);
    draw_btn(280, 346, 92,  42, "Suiv. >|", TH.card2, TH.txt, 0);
    draw_btn(380, 346, 74,  42, s->fav ? "Fav *" : "Fav", s->fav ? TH.warn : TH.card2,
             s->fav ? RGB(12, 16, 24) : TH.sub, s->fav);

    /* Volume + Dock Clock strip */
    draw_btn(28,  396, 62, 34, "Vol -", TH.card, TH.txt, 0);
    char vs[20]; snprintf(vs, sizeof vs, "Gain %d%%", (int)soft_vol);
    gfx_rrect(96, 396, 114, 34, 8, TH.bg, 256);
    gfx_text_c(&font_small, 153, 418, vs, TH.txt);
    draw_btn(216, 396, 62, 34, "Vol +", TH.card, TH.txt, 0);

    time_t now_t = time(NULL);
    struct tm *tm = localtime(&now_t);
    int chg = 0, bat = wup_battery(&chg);
    char dck[36];
    if (wup_time_known() && tm)
        snprintf(dck, sizeof dck, "%02d:%02d  |  %d%%%s", tm->tm_hour, tm->tm_min, bat >= 0 ? bat : 0, chg ? "+" : "");
    else
        snprintf(dck, sizeof dck, "Dock  |  %d%%%s", bat >= 0 ? bat : 0, chg ? "+" : "");
    gfx_rrect(290, 396, 164, 34, 8, TH.card, 256);
    gfx_text_c(&font_small, 372, 418, dck, TH.sub);

    /* Right Card: Station List */
    gfx_rrect(478, 60, 362, 382, 12, TH.panel, 256);
    gfx_rrect_outline(478, 60, 362, 382, 12, 1, TH.bdr);

    char lhdr[40]; snprintf(lhdr, sizeof lhdr, "Stations (%d)", list_cnt);
    gfx_text(&font_body, 492, 86, lhdr, TH.accent2);
    draw_btn(710, 68, 56, 26, "Haut", TH.card2, TH.txt, 0);
    draw_btn(772, 68, 56, 26, "Bas",  TH.card2, TH.txt, 0);

    for (int row = 0; row < 7; row++) {
        int li = list_scroll + row;
        if (li >= list_cnt) break;
        int si = list_map[li];
        station_t *st_it = &stations[si];
        int ry = 102 + row * 47;
        int act = (si == active_station);
        px_t c = RGB(st_it->r, st_it->g, st_it->b);

        gfx_rrect(490, ry, 338, 41, 8, act ? gfx_mix(TH.card, c, 70) : TH.card, 256);
        if (act) gfx_rrect_outline(490, ry, 338, 41, 8, 2, c);
        d2_disc(506, ry + 20, 6, c, 256);
        draw_trunc(&font_small, 520, ry + 18, 224, st_it->name, TH.txt);
        draw_trunc(&font_small, 520, ry + 35, 224, st_it->genre, TH.sub);
        if (st_it->fav) gfx_text(&font_small, 760, ry + 26, "*", TH.warn);
        if (act)        gfx_text(&font_small, 780, ry + 26, "PLAY", c);
    }

    /* Footer */
    gfx_fill(0, GFX_H - 28, GFX_W, 28, TH.panel);
    gfx_fill(0, GFX_H - 28, GFX_W, 1, TH.bdr);
    gfx_text(&font_small, 14, GFX_H - 9,
             "A Play/Pause  |  L/R Station  |  ZL/ZR Gain  |  X Fav  |  Y Theme  |  HOME", TH.sub);
    int rw = gfx_text_w(&font_small, pad_ip_str);
    gfx_text(&font_small, GFX_W - rw - 14, GFX_H - 9, pad_ip_str, net_ok ? TH.ok : TH.sub);
}

/* ===================== Main Loop ===================== */
int main(void) {
    wup_screen();
    const wup_handoff_t *ho = wup_handoff();
    if (ho && (ho->ui & WUP_UI_SET)) theme_idx = (ho->ui & WUP_UI_DARK) ? 0 : 1;
    orig_bl = wup_backlight_level();
    if (orig_bl < 20) orig_bl = 80;

    cfg_load();
    rebuild_list();

    radio_lock = wup_sem_new(1, 1);
    net_tid = wup_thread_start(net_thread_fn, NULL, 8192, 0);
    dec_tid = wup_thread_start(dec_thread_fn, NULL, 12288, 1);

    uint32_t start_us = wup_us();
    uint32_t last_draw_ms = 0;
    int was_touch = 0;

#ifdef RADIO_SHOT_VIEW
    if (RADIO_SHOT_VIEW == 1) { active_station = 0; cat_filter = 0; rebuild_list(); }
    else if (RADIO_SHOT_VIEW == 2) { active_station = 10; cat_filter = 3; rebuild_list(); }
    else if (RADIO_SHOT_VIEW == 3) { active_station = 11; night_mode = 1; }
#endif

    for (;;) {
        uint32_t up_ms = (wup_us() - start_us) / 1000u;
        unsigned p = wup_repeat();
        int tx = 0, ty = 0, down = wup_touch(&tx, &ty);
        int clicked = (down && !was_touch);
        was_touch = down;

        if (p & WUP_HOME) break;

        if (kbd_open) {
            if (p || clicked) handle_kbd_input(p, clicked, tx, ty);
        } else if (night_mode) {
            if (p & (WUP_B | WUP_Y)) { night_mode = 0; wup_backlight(orig_bl); }
            if (p & WUP_A) { want_play = !want_play; if (want_play) stream_gen++; }
            if (p & WUP_L) tune_station((active_station + MAX_STATIONS - 1) % MAX_STATIONS);
            if (p & WUP_R) tune_station((active_station + 1) % MAX_STATIONS);
            if (clicked) {
                if (in_r(tx, ty, 110, 386, 190, 48)) tune_station((active_station + MAX_STATIONS - 1) % MAX_STATIONS);
                else if (in_r(tx, ty, 322, 386, 210, 48)) { want_play = !want_play; if (want_play) stream_gen++; }
                else if (in_r(tx, ty, 554, 386, 190, 48)) { night_mode = 0; wup_backlight(orig_bl); }
            }
        } else {
            if (p & WUP_A) { want_play = !want_play; if (want_play) stream_gen++; }
            if (p & (WUP_L | WUP_UP))   tune_station((active_station + MAX_STATIONS - 1) % MAX_STATIONS);
            if (p & (WUP_R | WUP_DOWN)) tune_station((active_station + 1) % MAX_STATIONS);
            if (p & WUP_ZL) { soft_vol = soft_vol > 10 ? soft_vol - 10 : 10; cfg_save(); }
            if (p & WUP_ZR) { soft_vol = soft_vol < 100 ? soft_vol + 10 : 100; cfg_save(); }
            if (p & WUP_X)  { stations[active_station].fav = !stations[active_station].fav; cfg_save(); }
            if (p & WUP_Y)  { theme_idx = (theme_idx + 1) % 3; cfg_save(); }

            if (clicked) {
                for (int i = 0; i < 4; i++) {
                    if (in_r(tx, ty, 216 + i * 112, 7, 106, 36)) { cat_filter = i; list_scroll = 0; rebuild_list(); }
                }
                if (in_r(tx, ty, 670, 9, 76, 32)) {
                    kbd_open = 1; kbd_shift = 0;
                    snprintf(kbd_buf, sizeof kbd_buf, "%s", stations[16].url);
                } else if (in_r(tx, ty, 752, 9, 90, 32)) {
                    night_mode = 1; wup_backlight(15);
                } else if (in_r(tx, ty, 28, 346, 92, 42)) {
                    tune_station((active_station + MAX_STATIONS - 1) % MAX_STATIONS);
                } else if (in_r(tx, ty, 128, 346, 144, 42)) {
                    want_play = !want_play; if (want_play) stream_gen++;
                } else if (in_r(tx, ty, 280, 346, 92, 42)) {
                    tune_station((active_station + 1) % MAX_STATIONS);
                } else if (in_r(tx, ty, 380, 346, 74, 42)) {
                    stations[active_station].fav = !stations[active_station].fav; cfg_save();
                } else if (in_r(tx, ty, 28, 396, 62, 34)) {
                    soft_vol = soft_vol > 10 ? soft_vol - 10 : 10; cfg_save();
                } else if (in_r(tx, ty, 216, 396, 62, 34)) {
                    soft_vol = soft_vol < 100 ? soft_vol + 10 : 100; cfg_save();
                } else if (in_r(tx, ty, 710, 68, 56, 26)) {
                    if (list_scroll > 0) list_scroll--;
                } else if (in_r(tx, ty, 772, 68, 56, 26)) {
                    if (list_scroll + 7 < list_cnt) list_scroll++;
                } else {
                    for (int row = 0; row < 7; row++) {
                        int li = list_scroll + row;
                        if (li >= list_cnt) break;
                        if (in_r(tx, ty, 490, 102 + row * 47, 338, 41)) {
                            tune_station(list_map[li]);
                            break;
                        }
                    }
                }
            }
        }

        if (up_ms - last_draw_ms >= 33u) {
            last_draw_ms = up_ms;
            update_eq_anim(up_ms);
            if (night_mode) render_night_dock();
            else {
                gfx_fill(0, 0, GFX_W, GFX_H, TH.bg);
                render_main_ui();
                if (kbd_open) draw_kbd_modal();
            }
            gfx_present_all();
        }
        wup_sleep(16);
    }

    app_quit = 1;
    stream_gen++;
    if (dec_tid >= 0) { if (wup_thread_join(dec_tid, 400)) wup_thread_kill(dec_tid); }
    if (net_tid >= 0) { if (wup_thread_join(net_tid, 400)) wup_thread_kill(net_tid); }
    if (radio_lock >= 0) wup_sem_free(radio_lock);
    wup_backlight(orig_bl);
    return 0;
}
