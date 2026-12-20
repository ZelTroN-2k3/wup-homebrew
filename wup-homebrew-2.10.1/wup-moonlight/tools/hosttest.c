/* hosttest: gs.c on a computer, against a Sunshine (sunshine-gamepad) on the network: makes the identity, pairs (the
 * PIN is given here, entered in Sunshine), lists the apps, launches one streamed to a GamePad.
 *   cc -O1 -g -I../src -I<bearssl>/inc hosttest.c ../src/gs.c <bearssl>/build/libbearssl.a -o hosttest
 *   ./hosttest HOST info | pair PIN | apps | launch APPID | quit | art APPID OUT.png */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gs.h"

void gs_random(void *out, size_t n) { FILE *f = fopen("/dev/urandom", "rb"); if (!f || fread(out, 1, n, f) != n) abort(); fclose(f); }
static int dots;
static void tick(void) { if (++dots % 200 == 0) { fputc('.', stderr); fflush(stderr); } }

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "hosttest HOST info|pair PIN|apps|launch ID|quit|art ID OUT\n"); return 2; }
    clock_t t = clock();
    if (gs_identity("hosttest.id", tick)) { printf("identity: %s\n", gs_error()); return 1; }
    printf("identity ready (%.2f s of CPU)\n", (double)(clock() - t) / CLOCKS_PER_SEC);
    static gs_host h; FILE *f = fopen("hosttest.host", "rb");
    if (f) { if (fread(&h, 1, sizeof h, f) != sizeof h) memset(&h, 0, sizeof h); fclose(f); }
    snprintf(h.address, sizeof h.address, "%s", argv[1]);
    int r = 0;
    const char *what = argv[2];
    if (!strcmp(what, "info")) { r = gs_serverinfo(&h); printf("serverinfo %d: %s uuid %s game %d paired-here %d\n", r, h.name, h.uuid, h.current_game, h.cert_len > 0); }
    else if (!strcmp(what, "pair") && argc > 3) { gs_serverinfo(&h); r = gs_pair(&h, argv[3]); printf("pair: %d %s\n", r, r ? gs_error() : "paired"); }
    else if (!strcmp(what, "resume")) {             /* two app lists: the second resumes the first's TLS session */
        static gs_session ss; gs_use_session(&ss); gs_app a[32];
        for (int k = 0; k < 3; k++) {
            uint8_t before[32]; memcpy(before, ss.p.session_id, 32);
            clock_t c = clock(); r = gs_applist(&h, a, 32);
            printf("apps %d, %.1f ms of CPU, %s\n", r, (double)(clock() - c) * 1000 / CLOCKS_PER_SEC, k && !memcmp(before, ss.p.session_id, 32) ? "resumed (same session)" : "full handshake");
        }
    }
    else if (!strcmp(what, "apps")) { gs_app a[32]; r = gs_applist(&h, a, 32); for (int i = 0; i < r; i++) printf("%d %s\n", a[i].id, a[i].title); if (r < 0) printf("apps: %s\n", gs_error()); }
    else if (!strcmp(what, "launch") && argc > 3) { r = gs_launch(&h, atoi(argv[3]), 0, 0); printf("launch: %d %s\n", r, r ? gs_error() : "ok"); }
    else if (!strcmp(what, "quit")) { r = gs_quit(&h); printf("quit: %d %s\n", r, r ? gs_error() : "ok"); }
    else if (!strcmp(what, "art") && argc > 4) { static uint8_t b[1 << 20]; r = gs_appasset(&h, atoi(argv[3]), b, sizeof b); if (r > 0) { FILE *o = fopen(argv[4], "wb"); fwrite(b, 1, (size_t)r, o); fclose(o); } printf("art: %d %s\n", r, r < 0 ? gs_error() : "saved"); }
    f = fopen("hosttest.host", "wb"); fwrite(&h, 1, sizeof h, f); fclose(f);
    return r < 0;
}
