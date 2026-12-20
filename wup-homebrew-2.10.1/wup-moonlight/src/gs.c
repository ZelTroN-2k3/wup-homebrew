/* gs: GameStream (gs.h). The pairing steps are moonlight-common's (moonlight-embedded's libgamestream, client.c:
 * gs_pair), with SHA-256 (servers of version 7 and later: every Sunshine). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <bearssl.h>
#include "gs.h"

static char err[160];
const char *gs_error(void) { return err; }
static int fail(int r, const char *fmt, const char *a) { snprintf(err, sizeof err, fmt, a ? a : ""); return r; }

/* ---- this client's identity: an RSA key, and a self-signed certificate with it */
#define KEY_BITS 2048
#define KEY_MAGIC 0x31444947u                     /* "GID1" */
static struct {
    uint32_t magic, cert_len;
    uint8_t unique[8];                            /* (uniqueid: 16 hex digits) */
    uint8_t p[KEY_BITS / 16 + 4], q[KEY_BITS / 16 + 4], dp[KEY_BITS / 16 + 4], dq[KEY_BITS / 16 + 4], iq[KEY_BITS / 16 + 4];
    uint32_t plen, qlen, dplen, dqlen, iqlen;
    uint8_t cert[1024];                           /* DER */
} id;
static br_rsa_private_key sk;
static char unique_hex[17];
static char cert_pem_hex[2 * 1600];               /* the certificate as PEM text, as hex: pairing's clientcert */
static uint8_t cert_sig[KEY_BITS / 8];

/* DER, written backwards is awkward: forwards into a buffer, lengths patched by building inner parts first */
typedef struct { uint8_t *b; size_t n, max; } der_t;
static void put(der_t *d, const void *p, size_t n) { if (d->n + n <= d->max) memcpy(d->b + d->n, p, n); d->n += n; }
static void tlv(der_t *d, uint8_t tag, const void *p, size_t n) {
    uint8_t h[6]; size_t k = 0; h[k++] = tag;
    if (n < 0x80) h[k++] = (uint8_t)n;
    else if (n < 0x100) { h[k++] = 0x81; h[k++] = (uint8_t)n; }
    else { h[k++] = 0x82; h[k++] = (uint8_t)(n >> 8); h[k++] = (uint8_t)n; }
    put(d, h, k); put(d, p, n);
}
static void integer(der_t *d, const uint8_t *v, size_t n) {      /* a positive big-endian number */
    while (n > 1 && !v[0]) { v++; n--; }
    uint8_t t[KEY_BITS / 8 + 1]; size_t k = 0;
    if (v[0] & 0x80) t[k++] = 0;
    memcpy(t + k, v, n); tlv(d, 0x02, t, k + n);
}
static const uint8_t SHA256_RSA[] = { 0x30, 0x0d, 0x06, 0x09, 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x0b, 0x05, 0x00 };
static const uint8_t RSA_ENC[] = { 0x30, 0x0d, 0x06, 0x09, 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x01, 0x05, 0x00 };
static size_t name(uint8_t *out) {                /* CN=NVIDIA GameStream Client (what Moonlight's are called) */
    static const char cn[] = "NVIDIA GameStream Client";
    uint8_t a[64], s[72]; der_t A = { a, 0, sizeof a }, S = { s, 0, sizeof s }, N = { out, 0, 80 };
    static const uint8_t oid[] = { 0x06, 0x03, 0x55, 0x04, 0x03 };
    put(&A, oid, sizeof oid); tlv(&A, 0x0c, cn, sizeof cn - 1);
    tlv(&S, 0x30, a, A.n);
    uint8_t set[80]; der_t T = { set, 0, sizeof set }; tlv(&T, 0x31, s, S.n);
    tlv(&N, 0x30, set, T.n);
    return N.n;
}
static int make_cert(const uint8_t *n, size_t nlen, const uint8_t *e, size_t elen) {
    uint8_t tbs[700], tmp[600], nm[80]; der_t T = { tmp, 0, sizeof tmp };
    static const uint8_t ver[] = { 0xa0, 0x03, 0x02, 0x01, 0x02 }, serial[] = { 0x02, 0x01, 0x01 };
    put(&T, ver, sizeof ver); put(&T, serial, sizeof serial); put(&T, SHA256_RSA, sizeof SHA256_RSA);
    size_t nl = name(nm); put(&T, nm, nl);
    uint8_t v[40]; der_t V = { v, 0, sizeof v };
    tlv(&V, 0x17, "260101000000Z", 13); tlv(&V, 0x18, "20460101000000Z", 15);
    tlv(&T, 0x30, v, V.n);
    put(&T, nm, nl);
    uint8_t rk[300], rk2[310], bs[320], spki[340]; der_t K = { rk, 0, sizeof rk }, K2 = { rk2, 0, sizeof rk2 }, B = { bs, 0, sizeof bs }, P = { spki, 0, sizeof spki };
    integer(&K, n, nlen); integer(&K, e, elen); tlv(&K2, 0x30, rk, K.n);
    uint8_t z = 0; put(&B, &z, 1); put(&B, rk2, K2.n);
    put(&P, RSA_ENC, sizeof RSA_ENC); tlv(&P, 0x03, bs, B.n);
    uint8_t spki2[350]; der_t P2 = { spki2, 0, sizeof spki2 }; tlv(&P2, 0x30, spki, P.n); put(&T, spki2, P2.n);
    der_t TB = { tbs, 0, sizeof tbs }; tlv(&TB, 0x30, tmp, T.n);
    if (T.n > sizeof tmp || TB.n > sizeof tbs) return -1;
    /* signed with SHA-256, PKCS #1 v1.5 */
    uint8_t h[32]; br_sha256_context c; br_sha256_init(&c); br_sha256_update(&c, tbs, TB.n); br_sha256_out(&c, h);
    if (!br_rsa_i31_pkcs1_sign(BR_HASH_OID_SHA256, h, 32, &sk, cert_sig)) return -1;
    uint8_t sb[KEY_BITS / 8 + 1]; sb[0] = 0; memcpy(sb + 1, cert_sig, sizeof cert_sig);
    uint8_t body[1000]; der_t BD = { body, 0, sizeof body };
    put(&BD, tbs, TB.n); put(&BD, SHA256_RSA, sizeof SHA256_RSA); tlv(&BD, 0x03, sb, sizeof sb);
    der_t C = { id.cert, 0, sizeof id.cert }; tlv(&C, 0x30, body, BD.n);
    if (BD.n > sizeof body || C.n > sizeof id.cert) return -1;
    id.cert_len = (uint32_t)C.n;
    return 0;
}

/* the last BIT STRING of a certificate: its signature (pairing hashes it) */
static int der_len(const uint8_t *p, size_t n, size_t *hl, size_t *len) {
    if (n < 2) return -1;
    if (p[1] < 0x80) { *hl = 2; *len = p[1]; }
    else { int k = p[1] & 0x7f; if (k > 3 || n < (size_t)2 + k) return -1; *len = 0; for (int i = 0; i < k; i++) *len = *len << 8 | p[2 + i]; *hl = 2 + (size_t)k; }
    return *hl + *len <= n ? 0 : -1;
}
static int cert_signature(const uint8_t *der, size_t n, const uint8_t **sig, size_t *sig_len) {
    size_t hl, len;
    if (der_len(der, n, &hl, &len)) return -1;
    const uint8_t *p = der + hl, *end = p + len;
    for (int part = 0; part < 3 && p < end; part++) {             /* tbs, algorithm, signature */
        size_t h2, l2;
        if (der_len(p, (size_t)(end - p), &h2, &l2)) return -1;
        if (part == 2) { if (p[0] != 0x03 || l2 < 2) return -1; *sig = p + h2 + 1; *sig_len = l2 - 1; return 0; }
        p += h2 + l2;
    }
    return -1;
}

static void hex(char *out, const uint8_t *p, size_t n) { static const char d[] = "0123456789ABCDEF"; for (size_t i = 0; i < n; i++) { out[2 * i] = d[p[i] >> 4]; out[2 * i + 1] = d[p[i] & 15]; } out[2 * n] = 0; }
static int unhex(uint8_t *out, size_t max, const char *s, size_t len) {
    size_t n = len / 2;
    if (n > max) return -1;
    for (size_t i = 0; i < n; i++) {
        int v = 0;
        for (int k = 0; k < 2; k++) {
            char c = s[2 * i + k]; v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0'; else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10; else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10; else return -1;
        }
        out[i] = (uint8_t)v;
    }
    return (int)n;
}
static void make_pem_hex(void) {                  /* -----BEGIN CERTIFICATE-----, base64 in lines of 64, as hex */
    static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static char pem[1600]; size_t k = 0;
    k += (size_t)snprintf(pem + k, sizeof pem - k, "-----BEGIN CERTIFICATE-----\n");
    int col = 0;
    for (size_t i = 0; i < id.cert_len; i += 3) {
        uint32_t v = (uint32_t)id.cert[i] << 16 | (i + 1 < id.cert_len ? (uint32_t)id.cert[i + 1] << 8 : 0) | (i + 2 < id.cert_len ? id.cert[i + 2] : 0);
        pem[k++] = b64[v >> 18 & 63]; pem[k++] = b64[v >> 12 & 63];
        pem[k++] = i + 1 < id.cert_len ? b64[v >> 6 & 63] : '='; pem[k++] = i + 2 < id.cert_len ? b64[v & 63] : '=';
        if ((col += 4) == 64) { pem[k++] = '\n'; col = 0; }
    }
    if (col) pem[k++] = '\n';
    k += (size_t)snprintf(pem + k, sizeof pem - k, "-----END CERTIFICATE-----\n");
    hex(cert_pem_hex, (const uint8_t *)pem, k);
}

static void use_identity(void) {
    sk.n_bitlen = KEY_BITS;
    sk.p = id.p; sk.plen = id.plen; sk.q = id.q; sk.qlen = id.qlen;
    sk.dp = id.dp; sk.dplen = id.dplen; sk.dq = id.dq; sk.dqlen = id.dqlen; sk.iq = id.iq; sk.iqlen = id.iqlen;
    hex(unique_hex, id.unique, 8);
    const uint8_t *s; size_t sl;
    if (!cert_signature(id.cert, id.cert_len, &s, &sl) && sl == sizeof cert_sig) memcpy(cert_sig, s, sl);
    make_pem_hex();
}

static br_hmac_drbg_context drbg;
static int drbg_on;
static void rng(void *out, size_t n) {
    if (!drbg_on) { uint8_t s[32]; gs_random(s, sizeof s); br_hmac_drbg_init(&drbg, &br_sha256_vtable, s, sizeof s); drbg_on = 1; }
    br_hmac_drbg_generate(&drbg, out, n);
}
static void (*keygen_progress)(void);
static void progress_rng(const br_prng_class **ctx, void *out, size_t n) {     /* (BearSSL's keygen draws on this: a tick) */
    (void)ctx; if (keygen_progress) keygen_progress(); rng(out, n);
}

int gs_identity(const char *path, void (*progress)(void)) {
    FILE *f = fopen(path, "rb");
    if (f) {
        size_t k = fread(&id, 1, sizeof id, f); fclose(f);
        if (k == sizeof id && id.magic == KEY_MAGIC && id.cert_len && id.cert_len <= sizeof id.cert) { use_identity(); return 0; }
    }
    memset(&id, 0, sizeof id);
    keygen_progress = progress;
    static const br_prng_class progress_vt = { sizeof(br_prng_class *), 0, (void (*)(const br_prng_class **, void *, size_t))progress_rng, 0 };
    const br_prng_class *pv = &progress_vt;
    static uint8_t kbuf[BR_RSA_KBUF_PRIV_SIZE(KEY_BITS)], pbuf[BR_RSA_KBUF_PUB_SIZE(KEY_BITS)];
    br_rsa_public_key pk;
    if (!br_rsa_i31_keygen(&pv, &sk, kbuf, &pk, pbuf, KEY_BITS, 65537)) return fail(-1, "Something went wrong. Open Moonlight again.%s", NULL);
    keygen_progress = NULL;
    memcpy(id.p, sk.p, sk.plen); id.plen = (uint32_t)sk.plen; memcpy(id.q, sk.q, sk.qlen); id.qlen = (uint32_t)sk.qlen;
    memcpy(id.dp, sk.dp, sk.dplen); id.dplen = (uint32_t)sk.dplen; memcpy(id.dq, sk.dq, sk.dqlen); id.dqlen = (uint32_t)sk.dqlen;
    memcpy(id.iq, sk.iq, sk.iqlen); id.iqlen = (uint32_t)sk.iqlen;
    use_identity();
    rng(id.unique, sizeof id.unique); hex(unique_hex, id.unique, 8);
    if (make_cert(pk.n, pk.nlen, pk.e, pk.elen)) return fail(-1, "Something went wrong. Open Moonlight again.%s", NULL);
    id.magic = KEY_MAGIC;
    use_identity();
    f = fopen(path, "wb");
    if (!f || fwrite(&id, 1, sizeof id, f) != sizeof id) { if (f) fclose(f); return fail(-1, "There isn't enough space on your GamePad.%s", NULL); }
    fclose(f);
    return 0;
}

/* ---- HTTP and HTTPS: one GET, the whole response into a buffer */
#define RESP_MAX (64 * 1024)
static char *resp; static size_t resp_n;
static int sock = -1, io_timeout = 10000;
static int tcp_open(const char *host, int port) {
    struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &a.sin_addr) != 1) return fail(-1, "Check the IP address and try again.%s", NULL);
    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return fail(-1, "Can't connect right now. Try again.%s", NULL);
    if (connect(sock, (struct sockaddr *)&a, sizeof a)) { close(sock); sock = -1; return fail(-2, "Make sure your computer is on and Sunshine is open.%s", NULL); }
    return 0;
}
static void tcp_close(void) { if (sock >= 0) { close(sock); sock = -1; } }
static int low_read(void *ctx, unsigned char *buf, size_t len) {
    (void)ctx; struct pollfd p = { sock, POLLIN, 0 };
    if (poll(&p, 1, io_timeout) <= 0) return -1;
    ssize_t r = recv(sock, buf, len, 0);
    return r > 0 ? (int)r : -1;
}
static int low_write(void *ctx, const unsigned char *buf, size_t len) {
    (void)ctx; ssize_t r = send(sock, buf, len, 0);
    return r > 0 ? (int)r : -1;
}

/* the TLS client: TLS 1.2 with this client's certificate; the server is the one pinned (its key), or, while pairing,
   anyone (the PIN's exchange is what proves it) */
static br_ssl_client_context sc;
static br_x509_knownkey_context kk;
static br_x509_decoder_context dec;
static unsigned char iobuf[BR_SSL_BUFSIZE_BIDI];
static br_sslio_context ioc;
static uint8_t pin_key_n[KEY_BITS / 8 + 8], pin_key_e[8];
static void dec_append(void *ctx, const void *buf, size_t len) { (void)ctx; (void)buf; (void)len; }
static int pin_server(const gs_host *h) {
    br_x509_decoder_init(&dec, dec_append, NULL);
    br_x509_decoder_push(&dec, h->cert, h->cert_len);
    const br_x509_pkey *pk = br_x509_decoder_get_pkey(&dec);
    if (!pk || pk->key_type != BR_KEYTYPE_RSA || pk->key.rsa.nlen > sizeof pin_key_n || pk->key.rsa.elen > sizeof pin_key_e) return -1;
    memcpy(pin_key_n, pk->key.rsa.n, pk->key.rsa.nlen); memcpy(pin_key_e, pk->key.rsa.e, pk->key.rsa.elen);
    br_rsa_public_key k = { pin_key_n, pk->key.rsa.nlen, pin_key_e, pk->key.rsa.elen };
    br_x509_knownkey_init_rsa(&kk, &k, BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN);
    return 0;
}
static br_x509_certificate chain;
static gs_session *sess;
void gs_use_session(gs_session *s) { sess = s; }
static int tls_open(const gs_host *h) {
    if (!h->cert_len || pin_server(h)) return fail(-1, "Pair your GamePad with this computer first.%s", NULL);
    static br_x509_minimal_context xm;            /* (init_full wants one; the pinned key replaces it) */
    br_ssl_client_init_full(&sc, &xm, NULL, 0);
    br_ssl_engine_set_versions(&sc.eng, BR_TLS12, BR_TLS12);
    br_ssl_engine_set_ec(&sc.eng, &br_ec_all_m31);   /* (the 31-bit code: built as ARM in this app, quick on the GamePad) */
    br_ssl_engine_set_x509(&sc.eng, &kk.vtable);
    chain.data = id.cert; chain.data_len = id.cert_len;
    br_ssl_client_set_single_rsa(&sc, &chain, 1, &sk, br_rsa_i31_pkcs1_sign);
    br_ssl_engine_set_buffer(&sc.eng, iobuf, sizeof iobuf, 1);
    uint8_t s[32]; rng(s, sizeof s); br_ssl_engine_inject_entropy(&sc.eng, s, sizeof s);
    int resume = sess && sess->ok;
    if (resume) br_ssl_engine_set_session_parameters(&sc.eng, &sess->p);   /* (the computer may still know it: no key exchange) */
    br_ssl_client_reset(&sc, NULL, resume);
    br_sslio_init(&ioc, &sc.eng, low_read, NULL, low_write, NULL);
    return 0;
}

/* GET path?uniqueid=...&uuid=...&args from h; the body in resp. secure: HTTPS on 47984 */
static int get(const gs_host *h, int secure, const char *path, const char *args, int timeout_ms) {
    if (!resp && !(resp = malloc(RESP_MAX + 1))) return fail(-1, "There isn't enough memory. Close Moonlight and try again.%s", NULL);
    resp_n = 0; io_timeout = timeout_ms;
    int r = tcp_open(h->address, secure ? 47984 : 47989);
    if (r) return r;
    uint8_t u[16]; char uuid[33]; rng(u, sizeof u); hex(uuid, u, 16);
    size_t need = strlen(path) + strlen(args) + 256;
    char *req = malloc(need);
    if (!req) { tcp_close(); return fail(-1, "There isn't enough memory. Close Moonlight and try again.%s", NULL); }
    int n = snprintf(req, need, "GET /%s?uniqueid=%s&uuid=%s%s%s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n",
                     path, unique_hex, uuid, *args ? "&" : "", args, h->address);
    int bad = 0;
    if (secure) {
        if ((r = tls_open(h))) { free(req); tcp_close(); return r; }
        bad = br_sslio_write_all(&ioc, req, (size_t)n) || br_sslio_flush(&ioc);
        while (!bad && resp_n < RESP_MAX) { int k = br_sslio_read(&ioc, resp + resp_n, RESP_MAX - resp_n); if (k <= 0) break; resp_n += (size_t)k; }
        int e = br_ssl_engine_last_error(&sc.eng);
        if (sess && resp_n) { br_ssl_engine_get_session_parameters(&sc.eng, &sess->p); sess->ok = 1; }   /* (kept for the next one) */
        if (e && !resp_n) { free(req); tcp_close(); snprintf(err, sizeof err, "Can't connect securely. Pair your GamePad again."); (void)e; return -3; }
    } else {
        bad = send(sock, req, (size_t)n, 0) != n;
        while (!bad && resp_n < RESP_MAX) { int k = low_read(NULL, (unsigned char *)resp + resp_n, RESP_MAX - resp_n); if (k <= 0) break; resp_n += (size_t)k; }
    }
    free(req); tcp_close();
    resp[resp_n] = 0;
    char *body = strstr(resp, "\r\n\r\n");
    if (bad || !body) return fail(-4, "Make sure your computer is on and Sunshine is open.%s", NULL);
    int code = atoi(resp + 9);
    body += 4; resp_n -= (size_t)(body - resp); memmove(resp, body, resp_n + 1);
    return code;
}

/* XML: the text of the first <tag> from at (or NULL); its length in *n */
static const char *xml(const char *at, const char *tag, size_t *n) {
    char o[48], c[48]; snprintf(o, sizeof o, "<%s>", tag); snprintf(c, sizeof c, "</%s>", tag);
    const char *s = strstr(at, o); if (!s) return NULL; s += strlen(o);
    const char *e = strstr(s, c); if (!e) return NULL;
    *n = (size_t)(e - s); return s;
}
static int xml_int(const char *at, const char *tag, int def) { size_t n; const char *v = xml(at, tag, &n); return v ? atoi(v) : def; }
static void xml_str(const char *at, const char *tag, char *out, size_t max) {
    size_t n; const char *v = xml(at, tag, &n);
    if (!v) { out[0] = 0; return; }
    if (n >= max) n = max - 1;
    memcpy(out, v, n); out[n] = 0;
    for (char *p = out; (p = strstr(p, "&amp;")); ) memmove(p + 1, p + 5, strlen(p + 5) + 1);   /* (the one entity names use) */
}
static int status_ok(const char *what) {          /* <root status_code="200" ...> */
    const char *s = strstr(resp, "status_code=\"");
    if (!s) return fail(-5, "Your computer didn't respond. Try again.%s", NULL);
    int code = atoi(s + 13);
    if (code != 200) {
        const char *m = strstr(resp, "status_message=\"");
        char msg[100] = ""; if (m) { m += 16; const char *e = strchr(m, '"'); size_t k = e ? (size_t)(e - m) : 0; if (k >= sizeof msg) k = sizeof msg - 1; memcpy(msg, m, k); msg[k] = 0; }
        (void)what; (void)msg;
        snprintf(err, sizeof err, code == 401 ? "Pair your GamePad with this computer again." : strstr(msg, "already running") ? "Another game is running. Quit it first." : "Your computer didn't accept the request. Try again.");
        return code == 401 ? -401 : -6;
    }
    return 0;
}

int gs_serverinfo(gs_host *h) {
    /* paired: over HTTPS, which says whether the computer still has this GamePad. Only that answer forgets a pairing;
       a failed or slow connection never does (plain HTTP always says "not paired": it can't tell) */
    int r = h->cert_len ? get(h, 1, "serverinfo", "", 10000) : -1, secure = r == 200;
    if (r != 200) r = get(h, 0, "serverinfo", "", 5000);
    h->online = r == 200;
    if (r != 200) return r < 0 ? r : fail(-4, "Make sure your computer is on and Sunshine is open.%s", NULL);
    if (status_ok("Server info")) return -6;
    xml_str(resp, "hostname", h->name, sizeof h->name);
    xml_str(resp, "uniqueid", h->uuid, sizeof h->uuid);
    h->current_game = xml_int(resp, "currentgame", 0);
    if (secure && !xml_int(resp, "PairStatus", 1)) { h->cert_len = 0; h->paired = 0; }   /* (unpaired on the computer) */
    return 0;
}

/* ---- pairing */
static void sha256(const void *a, size_t an, const void *b, size_t bn, const void *c, size_t cn, uint8_t out[32]) {
    br_sha256_context x; br_sha256_init(&x);
    br_sha256_update(&x, a, an); if (b) br_sha256_update(&x, b, bn); if (c) br_sha256_update(&x, c, cn);
    br_sha256_out(&x, out);
}
static void aes_ecb(const uint8_t key[16], uint8_t *buf, size_t n, int enc) {
    if (enc) { br_aes_ct_cbcenc_keys k; br_aes_ct_cbcenc_init(&k, key, 16); for (size_t i = 0; i < n; i += 16) { uint8_t iv[16] = { 0 }; br_aes_ct_cbcenc_run(&k, iv, buf + i, 16); } }
    else { br_aes_ct_cbcdec_keys k; br_aes_ct_cbcdec_init(&k, key, 16); for (size_t i = 0; i < n; i += 16) { uint8_t iv[16] = { 0 }; br_aes_ct_cbcdec_run(&k, iv, buf + i, 16); } }
}
static int pair_step(gs_host *h, int secure, const char *args, int timeout_ms, const char *what) {
    int r = get(h, secure, "pair", args, timeout_ms);
    if (r != 200) return r < 0 ? r : fail(-6, "Your computer didn't accept the request. Try again.%s", NULL);
    if (status_ok(what)) return -6;
    if (xml_int(resp, "paired", 0) != 1) return fail(-7, "Pairing was canceled on your computer.%s", NULL);
    return 0;
}
int gs_pair(gs_host *h, const char *pin) {
    if (!id.cert_len) return fail(-1, "Open Moonlight again, then try again.%s", NULL);
    uint8_t salt[16], key_full[32], key[16];
    rng(salt, sizeof salt);
    sha256(salt, 16, pin, strlen(pin), NULL, 0, key_full); memcpy(key, key_full, 16);
    char salt_hex[33]; hex(salt_hex, salt, 16);
    size_t need = strlen(cert_pem_hex) + 200; char *args = malloc(need);
    if (!args) return fail(-1, "There isn't enough memory. Close Moonlight and try again.%s", NULL);
    /* 1: our certificate and the salt; the computer's certificate back, once its PIN is entered there */
    snprintf(args, need, "devicename=GamePad&updateState=1&phrase=getservercert&salt=%s&clientcert=%s", salt_hex, cert_pem_hex);
    int r = pair_step(h, 0, args, 180000, "Pairing");
    free(args);
    if (r) return r;
    size_t n; const char *v = xml(resp, "plaincert", &n);
    static uint8_t pem[4096]; int pl;
    if (!v || (pl = unhex(pem, sizeof pem - 1, v, n)) <= 0) return fail(-8, "Another device is pairing. Try again in a moment.%s", NULL);
    pem[pl] = 0;
    /* its PEM to DER */
    const char *b = strstr((char *)pem, "-----BEGIN CERTIFICATE-----"), *e = strstr((char *)pem, "-----END CERTIFICATE-----");
    if (!b || !e) return fail(-8, "This computer can't be paired.%s", NULL);
    b += 27;
    br_pem_decoder_context pd; (void)pd;
    size_t der_n = 0; uint32_t acc = 0; int bits = 0;
    uint8_t der[GS_CERT_MAX];
    for (const char *p = b; p < e; p++) {
        int c = *p, d;
        if (c >= 'A' && c <= 'Z') d = c - 'A'; else if (c >= 'a' && c <= 'z') d = c - 'a' + 26; else if (c >= '0' && c <= '9') d = c - '0' + 52;
        else if (c == '+') d = 62; else if (c == '/') d = 63; else continue;
        acc = acc << 6 | (uint32_t)d; bits += 6;
        if (bits >= 8) { bits -= 8; if (der_n < sizeof der) der[der_n++] = (uint8_t)(acc >> bits); }
    }
    const uint8_t *ssig; size_t ssig_n;
    if (cert_signature(der, der_n, &ssig, &ssig_n) || ssig_n > 512) return fail(-8, "This computer can't be paired.%s", NULL);
    gs_host tmp = *h; memcpy(tmp.cert, der, der_n); tmp.cert_len = (uint16_t)der_n;
    if (pin_server(&tmp)) return fail(-8, "This computer can't be paired.%s", NULL);
    br_rsa_public_key spk = { pin_key_n, 0, pin_key_e, 0 };
    { const br_x509_pkey *pk = br_x509_decoder_get_pkey(&dec); spk.nlen = pk->key.rsa.nlen; spk.elen = pk->key.rsa.elen; }
    /* 2: a challenge, encrypted with the PIN's key */
    uint8_t challenge[16], enc[16]; rng(challenge, 16); memcpy(enc, challenge, 16); aes_ecb(key, enc, 16, 1);
    char a2[128], hx[65]; hex(hx, enc, 16); snprintf(a2, sizeof a2, "devicename=GamePad&updateState=1&clientchallenge=%s", hx);
    if ((r = pair_step(h, 0, a2, 10000, "Pairing (2)"))) return r;
    v = xml(resp, "challengeresponse", &n);
    uint8_t cr[64]; int crn;
    if (!v || (crn = unhex(cr, sizeof cr, v, n)) < 48) return fail(-8, "Your computer didn't respond. Try again.%s", NULL);
    aes_ecb(key, cr, (size_t)crn & ~15u, 0);
    uint8_t server_hash[32], server_challenge[16]; memcpy(server_hash, cr, 32); memcpy(server_challenge, cr + 32, 16);
    /* 3: its challenge answered with our certificate's signature and a secret of ours */
    uint8_t secret[16], h3[32]; rng(secret, 16);
    sha256(server_challenge, 16, cert_sig, sizeof cert_sig, secret, 16, h3);
    aes_ecb(key, h3, 32, 1);
    char a3[160], hx3[65]; hex(hx3, h3, 32); snprintf(a3, sizeof a3, "devicename=GamePad&updateState=1&serverchallengeresp=%s", hx3);
    if ((r = pair_step(h, 0, a3, 10000, "Pairing (3)"))) return r;
    v = xml(resp, "pairingsecret", &n);
    uint8_t ps[16 + 512]; int psn;
    if (!v || (psn = unhex(ps, sizeof ps, v, n)) < 16 + 64) return fail(-8, "Your computer didn't respond. Try again.%s", NULL);
    /* its secret, signed: checked with its certificate's key; and our first challenge, which only the PIN answers */
    uint8_t sh[32], got[32]; sha256(ps, 16, NULL, 0, NULL, 0, sh);
    if (!br_rsa_i31_pkcs1_vrfy(ps + 16, (size_t)psn - 16, BR_HASH_OID_SHA256, 32, &spk, got) || memcmp(got, sh, 32))
        return fail(-9, "This computer couldn't be verified.%s", NULL);
    uint8_t expect[32]; sha256(challenge, 16, ssig, ssig_n, ps, 16, expect);
    if (memcmp(expect, server_hash, 32)) { gs_unpair(h); return fail(-10, "The PIN was incorrect. Try again.%s", NULL); }
    /* 4: our secret, signed */
    uint8_t mine[16 + KEY_BITS / 8], ms[32]; memcpy(mine, secret, 16);
    sha256(secret, 16, NULL, 0, NULL, 0, ms);
    if (!br_rsa_i31_pkcs1_sign(BR_HASH_OID_SHA256, ms, 32, &sk, mine + 16)) return fail(-1, "Something went wrong. Try again.%s", NULL);
    char *a4 = malloc(2 * sizeof mine + 100); if (!a4) return fail(-1, "There isn't enough memory. Close Moonlight and try again.%s", NULL);
    char *hx4 = malloc(2 * sizeof mine + 1); if (!hx4) { free(a4); return fail(-1, "There isn't enough memory. Close Moonlight and try again.%s", NULL); }
    hex(hx4, mine, sizeof mine); sprintf(a4, "devicename=GamePad&updateState=1&clientpairingsecret=%s", hx4);
    r = pair_step(h, 0, a4, 10000, "Pairing (4)"); free(a4); free(hx4);
    if (r) return r;
    /* 5: over HTTPS, the computer pinned */
    memcpy(h->cert, der, der_n); h->cert_len = (uint16_t)der_n;
    if ((r = pair_step(h, 1, "devicename=GamePad&updateState=1&phrase=pairchallenge", 10000, "Pairing (5)"))) { h->cert_len = 0; return r; }
    h->paired = 1;
    return 0;
}
int gs_unpair(gs_host *h) {
    get(h, 0, "unpair", "", 4000);
    h->cert_len = 0; h->paired = 0;
    return 0;
}

int gs_applist(gs_host *h, gs_app *apps, int max) {
    int r = get(h, 1, "applist", "", 10000);
    if (r != 200) return r < 0 ? r : fail(-6, "Your computer didn't accept the request. Try again.%s", NULL);
    if (status_ok("Apps")) return -6;
    int n = 0;
    for (const char *p = resp; n < max && (p = strstr(p, "<App>")); p += 5) {
        const char *e = strstr(p, "</App>"); if (!e) break;
        char one[512]; size_t k = (size_t)(e - p); if (k >= sizeof one) k = sizeof one - 1; memcpy(one, p, k); one[k] = 0;
        apps[n].id = xml_int(one, "ID", 0); apps[n].hdr = xml_int(one, "IsHdrSupported", 0);
        xml_str(one, "AppTitle", apps[n].title, sizeof apps[n].title);
        if (apps[n].id) n++;
    }
    return n;
}

int gs_launch(gs_host *h, int app_id, int resume, int host_audio) {
    uint8_t k[16]; rng(k, 16); char kh[33]; hex(kh, k, 16);
    uint32_t kid; rng(&kid, sizeof kid);
    char a[384];
    snprintf(a, sizeof a, "appid=%d&mode=854x480x60&additionalStates=1&sops=0&rikey=%s&rikeyid=%d&localAudioPlayMode=%d"
             "&surroundAudioInfo=196610&remoteControllersBitmap=1&gcmap=1&wupstream=1", app_id, kh, (int)(kid & 0x7fffffff), host_audio ? 1 : 0);
    int r = get(h, 1, resume ? "resume" : "launch", a, 30000);
    if (r != 200) return r < 0 ? r : fail(-6, "Your computer didn't accept the request. Try again.%s", NULL);
    if (status_ok(resume ? "Resume" : "Launch")) return -6;
    return 0;
}

int gs_quit(gs_host *h) {
    int r = get(h, 1, "cancel", "", 15000);
    if (r != 200) return r < 0 ? r : fail(-6, "Your computer didn't accept the request. Try again.%s", NULL);
    if (status_ok("Quit")) return -6;
    h->current_game = 0;
    return 0;
}

int gs_appasset(gs_host *h, int app_id, uint8_t *buf, size_t max) {
    char a[128]; snprintf(a, sizeof a, "appid=%d&AssetType=2&AssetIdx=0&wupstream=1&width=%d&height=%d", app_id, GS_COVER_W, GS_COVER_H);
    int r = get(h, 1, "appasset", a, 10000);
    if (r != 200) return r < 0 ? r : fail(-6, "No cover.%s", NULL);
    if (resp_n != (size_t)GS_COVER_W * GS_COVER_H * 2 || resp_n > max) return fail(-1, "No cover.%s", NULL);
    memcpy(buf, resp, resp_n);
    return (int)resp_n;
}
