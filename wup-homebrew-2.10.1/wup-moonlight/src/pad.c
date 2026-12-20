/* The GamePad's part of gs.c (randomness) and finding computers on the network (Sunshine announces itself with mDNS,
 * as _nvstream._tcp, and answers a query asked with the "unicast reply" bit to the asker directly). */
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <poll.h>
#include <unistd.h>
#include <bearssl.h>
#include "wup.h"
#include "gs.h"
#include "pad.h"

/* randomness: the microsecond timer around short sleeps (the scheduler's and the radio's jitter), and every call's
   time, mixed with SHA-256 into a pool; what is handed out comes from the pool, which is stirred again */
static br_sha256_context pool;
static int pool_on;
void gs_random(void *out, size_t n) {
    if (!pool_on) {
        br_sha256_init(&pool); pool_on = 1;
        for (int i = 0; i < 256; i++) { uint32_t a = wup_us(); wup_thread_sleep(1); uint32_t d = wup_us() - a; br_sha256_update(&pool, &d, sizeof d); }
        time_t now = time(NULL); br_sha256_update(&pool, &now, sizeof now);
    }
    uint8_t *o = out;
    while (n) {
        uint32_t t = wup_us(); br_sha256_update(&pool, &t, sizeof t);
        uint8_t h[32]; br_sha256_context c = pool; br_sha256_out(&c, h);
        br_sha256_update(&pool, h, sizeof h);
        size_t k = n < 16 ? n : 16;                /* (half of each hash: the rest stays secret) */
        memcpy(o, h, k); o += k; n -= k;
    }
}

/* mDNS: a PTR query for _nvstream._tcp.local, then every address that answers within ms */
int pad_discover(char found[][64], int max, int ms) {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return 0;
    struct sockaddr_in me = { .sin_family = AF_INET, .sin_port = htons(0), .sin_addr.s_addr = INADDR_ANY };
    bind(s, (struct sockaddr *)&me, sizeof me);
    static const uint8_t q[] = { 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
        9, '_', 'n', 'v', 's', 't', 'r', 'e', 'a', 'm', 4, '_', 't', 'c', 'p', 5, 'l', 'o', 'c', 'a', 'l', 0,
        0, 12, 0x80, 1 };                          /* PTR, IN, with the unicast-reply bit */
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(5353) };
    inet_pton(AF_INET, "224.0.0.251", &to.sin_addr);
    int n = 0;
    uint32_t t0 = wup_us(), last = 0;
    while ((int)(wup_us() - t0) / 1000 < ms) {
        if (!last || wup_us() - last > 700000) { sendto(s, q, sizeof q, 0, (struct sockaddr *)&to, sizeof to); last = wup_us(); }
        struct pollfd p = { s, POLLIN, 0 };
        if (poll(&p, 1, 100) <= 0) continue;
        uint8_t b[1500]; struct sockaddr_in from; socklen_t fl = sizeof from;
        int k = (int)recvfrom(s, b, sizeof b, 0, (struct sockaddr *)&from, &fl);
        if (k < 12 || !(b[2] & 0x80)) continue;    /* (answers only) */
        int has = 0;
        for (int i = 0; i + 9 <= k; i++) if (!memcmp(b + i, "_nvstream", 9)) { has = 1; break; }
        if (!has) continue;
        char ip[64]; inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip);
        int dup = 0;
        for (int i = 0; i < n; i++) if (!strcmp(found[i], ip)) dup = 1;
        if (!dup && n < max) strcpy(found[n++], ip);
    }
    close(s);
    return n;
}
