/* gs: GameStream, the protocol Moonlight speaks with Sunshine (and NVIDIA's GameStream): the computer's info, pairing
 * with a PIN, its apps and their art, launching, resuming and quitting. Plain C on BSD sockets and BearSSL: the same
 * code runs on the GamePad and, for testing, on a computer (tools/hosttest).
 *
 *   port 47989  HTTP: serverinfo, the first pairing steps
 *   port 47984  HTTPS, this client's certificate: everything else; the computer's certificate is pinned at pairing
 *
 * A launch asks for the GamePad's own stream (wupstream=1: sunshine-gamepad's gamepad.cpp), so no RTSP follows. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <bearssl.h>

#define GS_CERT_MAX 2048

typedef struct {
    char name[64];                        /* the computer's name (serverinfo's hostname) */
    char address[64];                     /* its IP address, as typed or found */
    char uuid[40];
    int paired;                           /* (this client's view: it has the computer's certificate) */
    int current_game;                     /* the app running there (0: none) */
    int online;                           /* answered the last serverinfo */
    uint16_t cert_len;                    /* the computer's certificate (DER), pinned at pairing */
    uint8_t cert[GS_CERT_MAX];
} gs_host;

/* a TLS session with a computer, kept: later connections resume it (no new key exchange: quick on the GamePad) */
typedef struct { int ok; br_ssl_session_parameters p; } gs_session;
void gs_use_session(gs_session *s);                                  /* for the requests that follow (NULL: none) */

typedef struct {
    int id;
    char title[64];
    int hdr;
} gs_app;

/* this client's key and certificate: loaded from path, or made (an RSA key: seconds on the GamePad) and saved there.
   progress, if any, is called now and then while the key is made. 0, or < 0 */
int gs_identity(const char *path, void (*progress)(void));

int gs_serverinfo(gs_host *h);                                       /* name, uuid, the app running; 0, or < 0 */
int gs_pair(gs_host *h, const char *pin);                            /* blocks until the PIN is entered on the computer */
int gs_unpair(gs_host *h);
int gs_applist(gs_host *h, gs_app *apps, int max);                   /* how many, or < 0 */
int gs_launch(gs_host *h, int app_id, int resume, int host_audio);   /* streamed to this GamePad; 0, or < 0 */
int gs_quit(gs_host *h);                                             /* the app running there ends */
/* an app's cover into buf, at the size the GamePad shows it (sunshine-gamepad scales it): GS_COVER_W x GS_COVER_H,
   RGB565 little endian. Its size, or < 0 (none: the default cover) */
#define GS_COVER_W 136
#define GS_COVER_H 181
int gs_appasset(gs_host *h, int app_id, uint8_t *buf, size_t max);

const char *gs_error(void);                                          /* the last failure, in words */

/* the platform's part (gs_pad.c on the GamePad, gs_host.c on a computer) */
void gs_random(void *out, size_t n);
