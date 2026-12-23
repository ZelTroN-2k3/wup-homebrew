/* httpd: lightweight non-blocking HTTP/1.1 server on TCP port 80 (lwIP raw API, under LOCK_TCPIP_CORE).
 * Supports HTTP/1.1 Keep-Alive, graceful ST_CLOSING drain (zero premature TCP RST), cached flash usage,
 * multi-chunk streaming per tick, and zero-malloc direct littlefs uploads/downloads. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include "lwip/tcp.h"
#include "lwip/tcpip.h"
#include "lwip/sys.h"
#include "httpd.h"
#include "menu.h"
#include "bootscreen.h"
#include "gfx.h"
#include "wup_ram.h"
#include "wupk.h"
#include "fs.h"
#include "wupfmt.h"
#include "version.h"
#include "folders.h"
#include "catalog.h"

typedef uint8_t u8; typedef uint32_t u32;

#define HTTP_NCONN    6
#define HTTP_PATHN    192
#define HTTP_HDRMAX   1536
#define HBUF_COUNT    2
#define HBUF_CAP      10240
#define WEB_CONSOLE_VER "1.0.5"
#define HTTP_IDLE_MS  15000u  /* idle keep-alive timeout */
#define HTTP_SPEC_MS  4000u   /* browser speculative preconnect (0 bytes received) */
#define HTTP_XFER_MS  25000u  /* active upload/download stall timeout */
#define HTTP_CLOSE_MS 2000u   /* wait for final ACK before tcp_close */

enum {
    ST_HDR = 0,     /* reading HTTP request line & headers */
    ST_UP_BODY,     /* streaming POST body to littlefs */
    ST_SEND_MEM,    /* streaming static/dynamic memory buffer */
    ST_SEND_FILE,   /* streaming littlefs file */
    ST_SEND_SHOT,   /* streaming live 854x480 24-bit BMP from front framebuffer */
    ST_CLOSING,     /* waiting for send buffer drain before clean tcp_close */
};

#define SHOT_ROW_BYTES (((GFX_W * 3) + 3) & ~3)
#define SHOT_PIX_BYTES ((u32)SHOT_ROW_BYTES * (u32)GFX_H)
#define SHOT_BMP_BYTES (54u + SHOT_PIX_BYTES)

typedef struct {
    int used, st, fin, dead;
    int keep_alive, reqs;
    struct tcp_pcb *pcb;
    struct pbuf *pend;
    u32 last_ms, close_ms;

    char hdr[HTTP_HDRMAX];
    int hdr_n;

    char method[8];
    char target[256];
    char path[HTTP_PATHN];
    int is_install, is_boot;
    int install_folder;
    u32 content_len, body_got;

    /* Response HTTP header buffer (streamed reliably with room checks) */
    char rhdr[256];
    int rhdr_len, rhdr_off;

    /* Streaming response from memory (HTML or JSON) */
    const u8 *mem_ptr;
    u32 mem_len, mem_off;
    int buf_idx;
    char tiny[256];

    /* Littlefs file handle (download or upload) */
    lfs_file_t f;
    u8 fbuf[256];
    struct lfs_file_config fcfg;
    int fopen;
    u8 xfer[1400];
    int xfer_n, xfer_off;

    /* Live screenshot state (reuses hbuf_pool slot as row buffer) */
    const px_t *shot_fb;
    int shot_y;
} hconn_t;

static struct tcp_pcb *hlistener;
static hconn_t hc[HTTP_NCONN];
static char hbuf_pool[HBUF_COUNT][HBUF_CAP];
static u8 hbuf_used[HBUF_COUNT];
static int h_apps_dirty;

static char *hbuf_acquire(hconn_t *c) {
    if (c->buf_idx >= 0 && c->buf_idx < HBUF_COUNT) return hbuf_pool[c->buf_idx];
    for (int i = 0; i < HBUF_COUNT; i++) {
        if (!hbuf_used[i]) {
            hbuf_used[i] = 1;
            c->buf_idx = i;
            return hbuf_pool[i];
        }
    }
    return NULL;
}
static void hbuf_release(hconn_t *c) {
    if (c->buf_idx >= 0 && c->buf_idx < HBUF_COUNT) {
        hbuf_used[c->buf_idx] = 0;
        c->buf_idx = -1;
    }
}

/* Cached flash usage so /api/status never repeatedly scans flash under LOCK_TCPIP_CORE */
static u32 fs_cache_ms;
static unsigned fs_cache_sz, fs_cache_used;
static int fs_cache_valid;
static void fs_cache_invalidate(void) { fs_cache_valid = 0; }
static void fs_cache_get(unsigned *sz, unsigned *used) {
    u32 now = sys_now();
    if (!fs_cache_valid || now - fs_cache_ms > 5000u) {
        fs_cache_sz = M.fs_ok ? fs_size_kb() : 0;
        fs_cache_used = M.fs_ok ? fs_used_kb() : 0;
        fs_cache_ms = now;
        fs_cache_valid = 1;
    }
    *sz = fs_cache_sz; *used = fs_cache_used;
}

/* ---- 32x32 Wii U blue "U" favicon.ico (PNG-in-ICO, 236 bytes) */
static const u8 FAVICON_ICO[] = {
    0x00,0x00,0x01,0x00,0x01,0x00,0x20,0x20,0x00,0x00,0x01,0x00,0x20,0x00,0xd6,0x00,
    0x00,0x00,0x16,0x00,0x00,0x00,0x89,0x50,0x4e,0x47,0x0d,0x0a,0x1a,0x0a,0x00,0x00,
    0x00,0x0d,0x49,0x48,0x44,0x52,0x00,0x00,0x00,0x20,0x00,0x00,0x00,0x20,0x08,0x06,
    0x00,0x00,0x00,0x73,0x7a,0x7a,0xf4,0x00,0x00,0x00,0x9d,0x49,0x44,0x41,0x54,0x78,
    0xda,0xed,0x57,0x41,0x12,0x80,0x20,0x08,0x54,0xc6,0x3f,0xe5,0x97,0xf2,0x41,0xf5,
    0xa5,0x7a,0x95,0x5d,0xab,0xd1,0x04,0x45,0xe8,0x00,0x57,0x61,0x76,0x59,0x1c,0x5c,
    0x9d,0xb3,0x50,0x0e,0x5f,0x3d,0xd9,0x8e,0xcc,0x8a,0x94,0xa2,0xc7,0x11,0xe0,0x06,
    0x6e,0x10,0x01,0x51,0xf0,0x02,0x06,0x88,0x82,0x17,0xb0,0xe0,0x1f,0x97,0xb0,0xd1,
    0x7d,0x5e,0x97,0x67,0xd1,0x7e,0xb2,0xe4,0xba,0x14,0xbd,0xba,0x02,0x46,0xc0,0x08,
    0x18,0x01,0x56,0x02,0xef,0x1d,0xa0,0xae,0xc0,0xe7,0x12,0x1a,0x21,0x50,0xea,0xb4,
    0xa7,0x7b,0x34,0x01,0x4c,0x27,0xbd,0x35,0x41,0x72,0xde,0x43,0x23,0xa0,0xa8,0x40,
    0xc9,0x05,0x6e,0x59,0xa9,0xe3,0x0a,0xbd,0xb3,0x25,0x3d,0xbb,0x28,0x53,0x2a,0xe9,
    0x88,0x6e,0xde,0xf0,0x47,0x9b,0xb0,0x62,0x9b,0x67,0x3b,0x63,0xc0,0x78,0xf7,0x99,
    0xb6,0x5c,0xfd,0x63,0x62,0xa1,0x1e,0x17,0x46,0xc4,0x35,0xb8,0xc7,0x61,0x58,0xea,
    0x00,0x00,0x00,0x00,0x49,0x45,0x4e,0x44,0xae,0x42,0x60,0x82,
};

/* ---- Embedded modern single-page Web Console (dark/light theme, 9 folders, multi-.wup installer, flash explorer) */
static const char INDEX_HTML[] =
"<!DOCTYPE html><html lang=\"fr\"><head><meta charset=\"utf-8\">"
"<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
"<link rel=\"icon\" type=\"image/x-icon\" href=\"/favicon.ico\">"
"<title>WUP Console — Wii U GamePad</title>"
"<style>"
":root{--bg:#0b0f17;--bg2:#111827;--card:#151c2c;--card2:#1c2538;--bdr:rgba(148,163,184,.16);--fg:#f1f5f9;--dim:#94a3b8;--ac:#0ea5e9;--ac2:#38bdf8;--ok:#10b981;--warn:#f59e0b;--err:#ef4444;--sh:0 8px 30px rgba(0,0,0,.35)}"
"html.light{--bg:#f1f5f9;--bg2:#e2e8f0;--card:#ffffff;--card2:#f8fafc;--bdr:rgba(15,23,42,.1);--fg:#0f172a;--dim:#64748b;--ac:#0284c7;--ac2:#0ea5e9;--sh:0 6px 24px rgba(15,23,42,.08)}"
"*{box-sizing:border-box}body{margin:0;font-family:Inter,system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--fg);min-height:100vh;padding:18px 16px 64px;line-height:1.45}"
".wrap{max-width:1120px;margin:0 auto;display:flex;flex-direction:column;gap:16px}"
".top{display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:12px;background:var(--card);border:1px solid var(--bdr);border-radius:18px;padding:14px 18px;box-shadow:var(--sh)}"
".brand{display:flex;align-items:center;gap:12px}.logo{width:38px;height:38px;border-radius:11px;background:linear-gradient(135deg,#0096c8,#2563eb);display:grid;place-items:center;color:#fff;font-weight:800;font-size:18px;box-shadow:0 4px 14px rgba(0,150,200,.4)}"
".btxt h1{margin:0;font-size:17px;font-weight:700;display:flex;align-items:center;gap:8px;flex-wrap:wrap}.btxt small{color:var(--dim);font-size:12px;display:flex;align-items:center;gap:6px}"
".dot{width:8px;height:8px;border-radius:50%;background:var(--ok);display:inline-block;box-shadow:0 0 8px var(--ok)}"
".pill{background:rgba(14,165,233,.16);color:var(--ac2);border:1px solid rgba(14,165,233,.3);padding:2px 9px;border-radius:999px;font-size:11px;font-weight:700}"
".tacts{display:flex;gap:8px;align-items:center}"
".stats{display:grid;grid-template-columns:repeat(auto-fit,minmax(210px,1fr));gap:12px}"
".stat{background:var(--card);border:1px solid var(--bdr);border-radius:16px;padding:14px 16px;box-shadow:var(--sh)}"
".stat .lbl{font-size:11px;text-transform:uppercase;letter-spacing:.6px;color:var(--dim);font-weight:600;display:flex;justify-content:space-between}"
".stat .val{font-size:20px;font-weight:700;margin-top:4px}.stat .sub{font-size:12px;color:var(--dim);margin-top:2px}"
".bar{height:7px;border-radius:99px;background:var(--bg2);overflow:hidden;margin-top:8px}.bar i{display:block;height:100%;border-radius:99px;background:linear-gradient(90deg,#0096c8,#38bdf8);transition:width .3s}.bar i.chg{background:linear-gradient(90deg,#059669,#34d399,#059669);background-size:200% 100%;animation:bchg 1.8s linear infinite}.bar i.low{background:linear-gradient(90deg,#dc2626,#f87171)}@keyframes bchg{0%{background-position:200% 0}100%{background-position:0 0}}"
".tabs{display:flex;gap:6px;background:var(--card);border:1px solid var(--bdr);border-radius:14px;padding:5px;flex-wrap:wrap}"
".tab{flex:1;min-width:130px;text-align:center;padding:9px 14px;border-radius:10px;border:0;background:transparent;color:var(--dim);font-weight:600;font-size:13px;cursor:pointer;transition:.18s}"
".tab:hover{color:var(--fg);background:var(--card2)}.tab.on{background:var(--ac);color:#fff;box-shadow:0 3px 12px rgba(14,165,233,.35)}"
".pane{display:none;flex-direction:column;gap:14px}.pane.on{display:flex}"
".card{background:var(--card);border:1px solid var(--bdr);border-radius:18px;padding:18px;box-shadow:var(--sh)}"
".chdr{display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:10px;margin-bottom:14px}"
".chdr h2{margin:0;font-size:15px;font-weight:700}"
".fgrid{display:grid;grid-template-columns:repeat(auto-fill,minmax(148px,1fr));gap:10px;margin-bottom:16px}"
".fcard{position:relative;background:var(--card2);border:1.5px solid var(--bdr);border-radius:14px;padding:12px 12px 11px;cursor:pointer;transition:.18s;text-align:left;color:var(--fg);display:flex;align-items:center;gap:10px}"
".fcard:hover{transform:translateY(-1px);border-color:var(--fc)}.fcard.on{border-color:var(--fc);background:color-mix(in srgb,var(--fc) 14%,var(--card2))}"
".fdot{width:12px;height:12px;border-radius:50%;background:var(--fc);flex-shrink:0}"
".fname{font-weight:600;font-size:13px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;padding-right:26px}"
".fbadge{position:absolute;top:8px;right:8px;min-width:24px;height:24px;padding:0 7px;border-radius:999px;background:var(--fc);color:#fff;font-size:11px;font-weight:700;display:grid;place-items:center;box-shadow:0 2px 6px rgba(0,0,0,.25)}"
".fbadge.zero{opacity:.48}"
".toolbar{display:flex;gap:10px;flex-wrap:wrap;align-items:center;margin-bottom:14px}"
"input[type=search],select{background:var(--card2);color:var(--fg);border:1px solid var(--bdr);border-radius:10px;padding:8px 12px;font-size:13px;outline:none}"
"input[type=search]{flex:1;min-width:200px}input[type=search]:focus,select:focus{border-color:var(--ac)}"
".agrid{display:grid;grid-template-columns:repeat(auto-fill,minmax(290px,1fr));gap:12px}"
".acard{background:var(--card2);border:1px solid var(--bdr);border-radius:14px;padding:14px;display:flex;flex-direction:column;gap:10px;transition:.16s}"
".acard:hover{border-color:rgba(56,189,248,.45)}"
".atop{display:flex;align-items:flex-start;justify-content:space-between;gap:8px}"
".aname{font-weight:700;font-size:14px;word-break:break-word}.ameta{font-size:12px;color:var(--dim);margin-top:2px}"
".cchip{font-size:11px;font-weight:700;color:#fff;padding:3px 9px;border-radius:999px;white-space:nowrap;flex-shrink:0}"
".abot{display:flex;align-items:center;justify-content:space-between;gap:8px;padding-top:8px;border-top:1px solid var(--bdr)}"
".abot select{padding:5px 8px;font-size:12px;border-radius:8px;flex:1}"
"button,.btn{background:var(--ac);color:#fff;border:0;border-radius:10px;padding:8px 13px;font-size:13px;font-weight:600;cursor:pointer;text-decoration:none;display:inline-flex;align-items:center;gap:6px;transition:.15s}"
"button:hover,.btn:hover{filter:brightness(1.1)}button.sec,.btn.sec{background:var(--card2);color:var(--fg);border:1px solid var(--bdr)}button.del{background:rgba(239,68,68,.15);color:#f87171;border:1px solid rgba(239,68,68,.3)}button.del:hover{background:var(--err);color:#fff}"
"button.sm,.btn.sm{padding:5px 10px;font-size:12px;border-radius:8px}button:disabled{opacity:.45;cursor:not-allowed}"
".drop{border:2px dashed var(--bdr);border-radius:16px;padding:32px 20px;text-align:center;cursor:pointer;transition:.2s;background:var(--card2)}"
".drop.on,.drop:hover{border-color:var(--ac);background:rgba(14,165,233,.08)}"
".drop b{font-size:15px;display:block;margin-bottom:4px}.qlist{display:flex;flex-direction:column;gap:8px;margin-top:12px}"
".qitem{background:var(--card2);border:1px solid var(--bdr);border-radius:10px;padding:9px 12px;font-size:13px;display:flex;justify-content:space-between;gap:10px}"
".bc{display:flex;align-items:center;gap:4px;flex-wrap:wrap;font-size:13px;color:var(--dim)}.bc a{color:var(--ac2);text-decoration:none;font-weight:600}"
".row{display:flex;align-items:center;justify-content:space-between;gap:10px;padding:10px 12px;border-bottom:1px solid var(--bdr);border-radius:10px}"
".row:hover{background:var(--card2)}.row:last-child{border-bottom:0}.nm{font-weight:600;word-break:break-all}.sub{font-size:12px;color:var(--dim)}.acts{display:flex;gap:6px;flex-wrap:wrap;flex-shrink:0}"
".toast{position:fixed;right:18px;bottom:18px;background:var(--card);border:1px solid var(--bdr);border-left:4px solid var(--ac);color:var(--fg);padding:11px 16px;border-radius:12px;box-shadow:var(--sh);font-size:13px;font-weight:600;transform:translateY(90px);opacity:0;transition:.25s;z-index:20;max-width:380px}"
".toast.on{transform:none;opacity:1}.toast.ok{border-left-color:var(--ok)}.toast.err{border-left-color:var(--err)}"
".modal{position:fixed;inset:0;background:rgba(0,0,0,.8);display:none;align-items:center;justify-content:center;padding:16px;z-index:30}"
".modal.on{display:flex}.modal-box{background:var(--card);border:1px solid var(--bdr);padding:16px;border-radius:18px;max-width:95vw;max-height:92vh;text-align:center}"
".modal img{max-width:100%;max-height:74vh;border-radius:10px;image-rendering:pixelated;display:block;margin:0 auto 10px}"
".bwrap{display:grid;grid-template-columns:minmax(260px,520px) 1fr;gap:18px;align-items:start}"
"@media(max-width:820px){.bwrap{grid-template-columns:1fr}}"
".bscreen{aspect-ratio:854/480;width:100%;border-radius:16px;border:3px solid var(--bdr);background:linear-gradient(180deg,#0f172a,#1e293b);overflow:hidden;display:flex;align-items:center;justify-content:center;position:relative;box-shadow:var(--sh)}"
".bscreen img{width:100%;height:100%;object-fit:contain;display:block}"
".bdef{text-align:center;color:#f1f5f9;padding:16px}.bdef .ulogo{width:64px;height:48px;border-radius:12px;background:linear-gradient(180deg,#38bdf8,#0096c8);margin:0 auto 12px;display:grid;place-items:center;font-weight:800;font-size:28px;color:#0f172a;box-shadow:0 8px 24px rgba(0,150,200,.45)}"
".bopts{display:flex;flex-direction:column;gap:12px}.brow{display:flex;gap:10px;flex-wrap:wrap;align-items:center}"
".sgal{display:grid;grid-template-columns:repeat(auto-fit,minmax(160px,1fr));gap:10px;margin:14px 0}"
".scard{background:var(--card2);border:1.5px solid var(--bdr);border-radius:14px;padding:10px;cursor:pointer;text-align:left;color:var(--fg);display:flex;flex-direction:column;gap:8px;transition:.16s}"
".scard:hover{border-color:var(--ac2);transform:translateY(-1px)}.scard.on{border-color:var(--ac);box-shadow:0 0 0 2px rgba(14,165,233,.28)}"
".sthumb{aspect-ratio:16/9;width:100%;border-radius:9px;display:flex;flex-direction:column;align-items:center;justify-content:center;font-weight:700;font-size:11px;overflow:hidden;border:1px solid rgba(255,255,255,.1)}"
".st0{background:linear-gradient(180deg,#0f172a,#1e293b);color:#38bdf8}.st1{background:#060a0f;color:#34e88e;font-family:monospace;align-items:flex-start;padding:8px;font-size:9px;line-height:1.35}"
".st2{background:linear-gradient(180deg,#0a081c 65%,#2b124d 100%);color:#ffd43b;font-family:monospace}.st3{background:linear-gradient(180deg,#120624,#450e5c 62%,#160828);color:#22d3ee}"
".ft{display:flex;align-items:center;justify-content:space-between;flex-wrap:wrap;gap:10px;background:var(--card);border:1px solid var(--bdr);border-radius:16px;padding:12px 18px;font-size:12px;color:var(--dim);box-shadow:var(--sh)}"
".ft-l,.ft-r{display:flex;align-items:center;gap:8px;flex-wrap:wrap}.ft a{color:var(--ac2);text-decoration:none;font-weight:600}.ft a:hover{text-decoration:underline}"
"</style></head><body><div class=\"wrap\">"
"<div class=\"top\">"
" <div class=\"brand\"><div class=\"logo\">U</div><div class=\"btxt\"><h1>Wii U GamePad Console <span class=\"pill\" id=\"ver\">wup-homebrew</span></h1><small><i class=\"dot\"></i><span id=\"netline\">Connexion…</span></small></div></div>"
" <div class=\"tacts\"><button class=\"sec\" onclick=\"takeShot()\">Capture</button><button class=\"sec\" id=\"tbtn\" onclick=\"toggleTheme()\">Thème</button><button onclick=\"refreshAll()\">Actualiser</button></div>"
"</div>"
"<div class=\"stats\">"
" <div class=\"stat\"><div class=\"lbl\"><span>Batterie</span><span id=\"bchg\"></span></div><div class=\"val\" id=\"bat\">—</div><div class=\"bar\"><i id=\"bbar\" style=\"width:0\"></i></div></div>"
" <div class=\"stat\"><div class=\"lbl\"><span>Réseau Wi-Fi</span><span>Port 80</span></div><div class=\"val\" id=\"net\">—</div><div class=\"sub\" id=\"fw\">Firmware —</div></div>"
" <div class=\"stat\"><div class=\"lbl\"><span>Stockage Flash</span><span id=\"spct\">0%</span></div><div class=\"val\" id=\"sto\">—</div><div class=\"bar\"><i id=\"sbar\" style=\"width:0\"></i></div></div>"
" <div class=\"stat\"><div class=\"lbl\"><span>Applications</span><span>9 dossiers</span></div><div class=\"val\" id=\"appc\">—</div><div class=\"sub\" id=\"fsum\">Chargement…</div></div>"
"</div>"
"<div class=\"tabs\">"
" <button class=\"tab on\" data-t=\"apps\" onclick=\"setTab('apps')\">Applications &amp; Dossiers</button>"
" <button class=\"tab\" data-t=\"inst\" onclick=\"setTab('inst')\">Installer (.wup)</button>"
" <button class=\"tab\" data-t=\"boot\" onclick=\"setTab('boot')\">Boot-Screen</button>"
" <button class=\"tab\" data-t=\"files\" onclick=\"setTab('files')\">Explorateur Flash</button>"
"</div>"
"<div class=\"pane on\" id=\"p-apps\">"
" <div class=\"card\">"
"  <div class=\"chdr\"><h2>Dossiers du Homebrew Menu</h2><button class=\"sec sm\" id=\"allbtn\" onclick=\"pickFolder(-1)\">Tout afficher</button></div>"
"  <div class=\"fgrid\" id=\"fgrid\"></div>"
"  <div class=\"toolbar\"><input type=\"search\" id=\"q\" placeholder=\"Rechercher une application, auteur, version…\" oninput=\"renderApps()\"><span class=\"sub\" id=\"acnt\"></span></div>"
"  <div class=\"agrid\" id=\"alist\"></div>"
" </div>"
"</div>"
"<div class=\"pane\" id=\"p-inst\">"
" <div class=\"card\">"
"  <div class=\"chdr\"><h2>Installer des applications (.wup)</h2><div style=\"display:flex;align-items:center;gap:8px\"><span class=\"sub\">Dossier cible :</span><select id=\"ifolder\"><option value=\"-1\">Automatique</option></select></div></div>"
"  <div class=\"drop\" id=\"dz\" onclick=\"$('wupf').click()\"><b>Glissez vos fichiers .wup ici ou cliquez pour parcourir</b><span class=\"sub\">Installation directe dans /apps/ avec rafraîchissement instantané sur le GamePad</span><input type=\"file\" id=\"wupf\" accept=\".wup\" multiple style=\"display:none\"></div>"
"  <div class=\"bar\" id=\"wbarw\" style=\"display:none\"><i id=\"wbar\" style=\"width:0\"></i></div>"
"  <div class=\"qlist\" id=\"qlist\"></div>"
" </div>"
"</div>"
"<div class=\"pane\" id=\"p-boot\">"
" <div class=\"card\">"
"  <div class=\"chdr\"><h2>Galerie de styles Boot-Screen &amp; Image perso.</h2><span class=\"pill\" id=\"bstate\">—</span></div>"
"  <div class=\"brow\" style=\"margin-bottom:8px\"><span class=\"sub\">Styles intégrés (animés 60 FPS + carillon + LED HOME) :</span>"
"  <div style=\"margin-left:auto;display:flex;align-items:center;gap:8px\"><label class=\"sub\">Durée :</label><select id=\"bdur\" onchange=\"setBootDur(this.value)\"><option value=\"0\">1 s</option><option value=\"1\">2 s (défaut)</option><option value=\"2\">4 s</option><option value=\"3\">6 s</option><option value=\"4\">Jusqu'à appui</option></select></div></div>"
"  <div class=\"sgal\" id=\"sgal\">"
"   <button class=\"scard\" data-s=\"0\" onclick=\"setBootStyle(0)\"><div class=\"sthumb st0\"><div style=\"width:28px;height:20px;border-radius:6px;background:#0ea5e9;color:#0f172a;display:grid;place-items:center;font-weight:900;margin-bottom:4px\">U</div>Homebrew Menu</div><b>Moderne Wii U</b><span class=\"sub\">Halos &amp; barre lumineuse</span></button>"
"   <button class=\"scard\" data-s=\"1\" onclick=\"setBootStyle(1)\"><div class=\"sthumb st1\">WUP BIOS ARM926<br>[OK] SDRAM 4MB<br>[OK] Wi-Fi+NFC<br>wup@pad:~$ _</div><b>BIOS / Terminal</b><span class=\"sub\">Séquence POST technique</span></button>"
"   <button class=\"scard\" data-s=\"2\" onclick=\"setBootStyle(2)\"><div class=\"sthumb st2\">★ [ U ] ★<span style=\"color:#f43f9e;margin-top:3px\">8-BIT EDITION</span></div><b>Rétro Pixel</b><span class=\"sub\">Arcade 8-bit &amp; grille</span></button>"
"   <button class=\"scard\" data-s=\"3\" onclick=\"setBootStyle(3)\"><div class=\"sthumb st3\"><span style=\"color:#ffce44\">☀</span>WUP // HOMEBREW<span style=\"color:#f43f9e;font-size:9px\">━━━━━</span></div><b>Néon Cyberwave</b><span class=\"sub\">Soleil Synthwave &amp; néon</span></button>"
"  </div>"
"  <div class=\"bwrap\">"
"   <div class=\"bscreen\" id=\"bprev\"><div class=\"bdef\"><div class=\"ulogo\">U</div><b>Homebrew Menu</b><div class=\"sub\" style=\"margin-top:4px;color:#94a3b8\">Animation intégrée active</div></div></div>"
"   <div class=\"bopts\">"
"    <div class=\"sub\">Ou envoyez votre propre image (<b>PNG, JPG, WebP, BMP</b>) : convertie automatiquement en <b>BMP 24 bits</b> (<code>/config/boot.bmp</code>) et affichée au démarrage du GamePad.</div>"
"    <div class=\"brow\"><label class=\"sub\">Résolution :</label><select id=\"bres\"><option value=\"427x240\" selected>427×240 Compact (~300 Ko, upscalé 2×)</option><option value=\"854x480\">854×480 HD natif (~1,2 Mo)</option></select>"
"    <label class=\"sub\">Cadrage :</label><select id=\"bfit\"><option value=\"cover\" selected>Remplir (plein écran)</option><option value=\"contain\">Ajuster (image entière)</option></select></div>"
"    <div class=\"drop\" id=\"bdz\" onclick=\"$('bootf').click()\"><b>Glissez une image perso. ici ou cliquez pour choisir</b><span class=\"sub\">PNG, JPG, WebP ou BMP — conversion automatique dans le navigateur</span><input type=\"file\" id=\"bootf\" accept=\"image/*,.bmp\" style=\"display:none\"></div>"
"    <div class=\"bar\" id=\"bbarw\" style=\"display:none\"><i id=\"bbar2\" style=\"width:0\"></i></div>"
"    <div class=\"brow\"><button class=\"del\" id=\"bdel\" onclick=\"delBoot()\" disabled>Supprimer l'image perso. (utiliser le style intégré)</button></div>"
"   </div>"
"  </div>"
" </div>"
"</div>"
"<div class=\"pane\" id=\"p-files\">"
" <div class=\"card\">"
"  <div class=\"chdr\"><div class=\"bc\" id=\"bc\">/</div><div class=\"acts\"><button class=\"sec sm\" onclick=\"goUp()\">Parent</button><button class=\"sm\" onclick=\"$('upf').click()\">Envoyer</button><input type=\"file\" id=\"upf\" multiple style=\"display:none\"><button class=\"sec sm\" onclick=\"mkDir()\">+ Dossier</button></div></div>"
"  <div class=\"bar\" id=\"ubarw\" style=\"display:none\"><i id=\"ubar\" style=\"width:0\"></i></div>"
"  <div id=\"flist\"></div>"
" </div>"
"</div>"
"<footer class=\"ft\">"
" <div class=\"ft-l\"><b>WUP Web Console</b><span class=\"pill\">v" WEB_CONSOLE_VER "</span><span>•</span><span id=\"fver\">Homebrew Menu</span><span>•</span><span>ZelTroN-2k3 (GPL-3.0)</span></div>"
" <div class=\"ft-r\"><a href=\"https://github.com/ZelTroN-2k3/wup-homebrew\" target=\"_blank\" rel=\"noopener\">GitHub</a><span>·</span><a href=\"https://freelance-addons.net/wup/\" target=\"_blank\" rel=\"noopener\">Store &amp; Portail</a><span>·</span><a href=\"/api/status\" target=\"_blank\">API JSON</a></div>"
"</footer>"
"</div>"
"<div class=\"toast\" id=\"toast\"></div>"
"<div class=\"modal\" id=\"mod\" onclick=\"this.classList.remove('on')\"><div class=\"modal-box\" onclick=\"event.stopPropagation()\"><img id=\"mimg\"><div class=\"sub\" id=\"mcap\" style=\"margin-bottom:10px;max-width:520px\"></div><div class=\"brow\" style=\"justify-content:center\"><button id=\"mref\" class=\"sec\" style=\"display:none\" onclick=\"takeShot()\">Capturer</button><button id=\"mshots\" class=\"sec\" style=\"display:none\" onclick=\"openShots()\">Dossier /screenshots</button><button id=\"mpng\" style=\"display:none\" onclick=\"dlShotPng()\">Télécharger PNG</button><a id=\"mbmp\" class=\"btn sec\" style=\"display:none\" href=\"/api/screenshot\" download=\"gamepad-screenshot.bmp\">BMP</a><button class=\"sec\" onclick=\"$('mod').classList.remove('on')\">Fermer</button></div></div></div>"
"<script>"
"let cur='/',busy=false,S=null,selF=-1,toastT=0,shotUrl='';"
"const $=id=>document.getElementById(id);"
"if(localStorage.getItem('wup_theme')==='light')document.documentElement.classList.add('light');"
"function toggleTheme(){document.documentElement.classList.toggle('light');localStorage.setItem('wup_theme',document.documentElement.classList.contains('light')?'light':'dark');}"
"function setTab(t){document.querySelectorAll('.tab').forEach(b=>b.classList.toggle('on',b.dataset.t===t));document.querySelectorAll('.pane').forEach(p=>p.classList.toggle('on',p.id==='p-'+t));}"
"function fmt(b){if(b<1024)return b+' o';if(b<1048576)return Math.round(b/1024)+' Ko';return (b/1048576).toFixed(1).replace('.',',')+' Mo';}"
"function esc(s){return String(s).replace(/[&<>\"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','\"':'&quot;',\"'\":'&#39;'}[c]));}"
"function joinP(d,n){return d==='/'?'/'+n:d+'/'+n;}"
"function toast(t,ok=1){const e=$('toast');e.textContent=t;e.className='toast on '+(ok?'ok':'err');clearTimeout(toastT);toastT=setTimeout(()=>e.classList.remove('on'),3600);}"
"async function apiJson(u,o){for(let k=0;k<2;k++){try{const r=await fetch(u,o);if(!r.ok)throw new Error('HTTP '+r.status);return await r.json();}catch(e){if(k===1)throw e;await new Promise(z=>setTimeout(z,250));}}}"
"function pickFolder(id){selF=id;renderFolders();renderApps();}"
"function renderFolders(){"
" if(!S)return;"
" const cnt=Array(S.folders.length).fill(0);S.apps.forEach(a=>{if(cnt[a.folder]!==undefined)cnt[a.folder]++;});"
" $('allbtn').className=(selF===-1?'sm':'sec sm');$('allbtn').textContent='Toutes ('+S.apps.length+')';"
" $('fgrid').innerHTML=S.folders.map(f=>`<button class=\"fcard ${selF===f.id?'on':''}\" style=\"--fc:${f.color}\" onclick=\"pickFolder(${f.id})\"><span class=\"fdot\"></span><span class=\"fname\">${esc(f.name)}</span><span class=\"fbadge ${cnt[f.id]?'':'zero'}\">${cnt[f.id]}</span></button>`).join('');"
" const usedF=cnt.filter(x=>x>0).length;$('fsum').textContent=usedF+' / '+S.folders.length+' dossiers actifs';"
" const sel=$('ifolder');if(sel.options.length<=1){S.folders.forEach(f=>{const o=document.createElement('option');o.value=f.id;o.textContent=f.name;sel.appendChild(o);});}"
"}"
"function renderApps(){"
" if(!S)return;"
" const q=($('q').value||'').trim().toLowerCase();"
" const list=S.apps.filter(a=>(selF<0||a.folder===selF)&&(!q||(a.name+' '+a.author+' '+a.version).toLowerCase().includes(q))).sort((a,b)=>a.name.localeCompare(b.name));"
" $('acnt').textContent=list.length+' application'+(list.length>1?'s':'')+(selF>=0?' dans '+S.folders[selF].name:'');"
" if(!list.length){$('alist').innerHTML='<div class=\"sub\">Aucune application dans ce filtre.</div>';return;}"
" $('alist').innerHTML=list.map(a=>{"
"  const f=S.folders[a.folder]||S.folders[0];"
"  const opts=S.folders.map(x=>`<option value=\"${x.id}\" ${x.id===a.folder?'selected':''}>${esc(x.name)}</option>`).join('');"
"  const dir=a.path.replace(/\\/[^/]+$/,'');const delP=dir==='/apps'?a.path:dir;"
"  return `<div class=\"acard\"><div class=\"atop\"><div><div class=\"aname\">${esc(a.name)}</div><div class=\"ameta\">v${esc(a.version||'?')}${a.author?' • '+esc(a.author):''}</div></div><span class=\"cchip\" style=\"background:${f.color}\">${esc(f.name)}</span></div><div class=\"sub\" style=\"opacity:.7\">${esc(a.path)}</div><div class=\"abot\"><select data-p=\"${esc(a.path)}\" onchange=\"moveApp(this.dataset.p,this.value)\">${opts}</select><button class=\"del sm\" data-p=\"${esc(delP)}\" onclick=\"delItem(this.dataset.p,1)\">Suppr.</button></div></div>`;"
" }).join('');"
"}"
"async function moveApp(path,fid){try{await apiJson('/api/folder?path='+encodeURIComponent(path)+'&folder='+fid,{method:'POST'});const a=S.apps.find(x=>x.path===path);if(a)a.folder=Number(fid);renderFolders();renderApps();toast('Dossier mis à jour : '+S.folders[fid].name,1);}catch{toast('Modification impossible',0);}}"
"async function loadStatus(){"
" try{"
"  S=await apiJson('/api/status');"
"  $('ver').textContent='v'+S.version;$('fver').textContent='Homebrew Menu v'+S.version;$('fw').textContent='Firmware '+(S.firmware||'—');"
"  const bb=$('bbar');if(S.charging){$('bat').textContent=S.battery>=0?'⚡ '+S.battery+'%':'⚡ En charge';$('bchg').textContent=S.ac?'Secteur / Socle':'En charge';bb.className='chg';bb.style.width=(S.battery>=0?Math.min(100,S.battery):100)+'%';}else if(S.battery>=0){$('bat').textContent=S.battery+'%';$('bchg').textContent=S.ac?'Secteur (chargé)':'Batterie';bb.className=S.battery<=20?'low':'';bb.style.width=Math.min(100,S.battery)+'%';}else{$('bat').textContent='—';$('bchg').textContent='Inconnu';bb.className='';bb.style.width='0%';}"
"  $('net').textContent=S.ssid||'Wi-Fi';$('netline').textContent=(S.ssid||'Wi-Fi')+' • '+S.ip;"
"  const fr=Math.max(0,S.fs_size_kb-S.fs_used_kb),pct=S.fs_size_kb?Math.min(100,Math.round(S.fs_used_kb*100/S.fs_size_kb)):0;"
"  $('sto').textContent=fmt(fr*1024)+' libres';$('spct').textContent=pct+'%';$('sbar').style.width=pct+'%';"
"  $('appc').textContent=S.apps.length;"
"  renderFolders();renderApps();renderBoot();"
" }catch(e){toast('Erreur de connexion au GamePad',0);}"
"}"
"const BSTYLES=['Moderne Wii U','BIOS / Terminal','Rétro Pixel','Néon Cyberwave'];"
"function renderBoot(){"
" if(!S)return;"
" const st=$('bstate'),pv=$('bprev'),dl=$('bdel'),si=S.boot_style||0;"
" $('bdur').value=String(S.boot_dur??1);"
" document.querySelectorAll('#sgal .scard').forEach(b=>b.classList.toggle('on',!S.boot_custom&&Number(b.dataset.s)===si));"
" if(S.boot_custom){st.textContent='Image perso. (/config/boot.bmp)';dl.disabled=false;pv.innerHTML='<img src=\"/api/bootscreen?t='+Date.now()+'\" alt=\"Boot-Screen\">';}"
" else{"
"  st.textContent=S.boot_on?('Style : '+(BSTYLES[si]||BSTYLES[0])):'Désactivé dans Réglages';"
"  dl.disabled=true;"
"  const bg=['linear-gradient(180deg,#0f172a,#1e293b)','#060a0f','linear-gradient(180deg,#0a081c 65%,#2b124d 100%)','linear-gradient(180deg,#120624,#450e5c 62%,#160828)'][si];"
"  pv.style.background=bg;"
"  if(si===1)pv.innerHTML='<div style=\"width:100%;padding:22px;font-family:monospace;color:#34e88e;font-size:13px;line-height:1.6\"><b>WUP-HOMEBREW UEFI/BIOS v'+esc(S.version)+'</b><br>[ OK ] CPU ARM926EJ-S @ 108 MHz<br>[ OK ] SDRAM 4 MB + 854x480 RGB565<br>[ OK ] LittleFS + Wi-Fi + NFC + IR<br><span style=\"color:#38bdf8\">wup@gamepad:~$ _</span></div>';"
"  else if(si===2)pv.innerHTML='<div class=\"bdef\" style=\"font-family:monospace\"><div style=\"font-size:34px;color:#38bdf8;font-weight:900;text-shadow:3px 3px #000\">[ U ]</div><b style=\"font-size:20px;color:#fff\">HOMEBREW MENU</b><div style=\"color:#ffd43b;font-size:12px;margin-top:6px\">8-BIT ARCADE EDITION</div></div>';"
"  else if(si===3)pv.innerHTML='<div class=\"bdef\"><div style=\"width:72px;height:72px;border-radius:50%;background:linear-gradient(180deg,#ffce44,#f43f94);margin:0 auto 10px;display:grid;place-items:center;font-weight:900;font-size:28px;color:#0f172a;box-shadow:0 0 28px rgba(244,63,158,.6)\">U</div><b style=\"color:#22d3ee;letter-spacing:1.5px\">WUP // HOMEBREW</b><div style=\"height:4px;width:160px;margin:10px auto 0;border-radius:9px;background:linear-gradient(90deg,#22d3ee,#f43f9e)\"></div></div>';"
"  else pv.innerHTML='<div class=\"bdef\"><div class=\"ulogo\">U</div><b>Homebrew Menu</b><div class=\"sub\" style=\"margin-top:4px;color:#94a3b8\">'+(S.boot_on?'Style Moderne Wii U actif':'Désactivé dans Réglages › Apparence')+'</div></div>';"
" }"
"}"
"async function setBootStyle(s){try{await apiJson('/api/bootscreen/style?style='+s+'&clear=1',{method:'POST'});toast('Style Boot-Screen : '+BSTYLES[s],1);await loadStatus();}catch{toast('Changement de style impossible',0);}}"
"async function setBootDur(d){try{await apiJson('/api/bootscreen/dur?dur='+d,{method:'POST'});toast('Durée du Boot-Screen mise à jour !',1);await loadStatus();}catch{toast('Changement de durée impossible',0);}}"
"function imgToBmp(img,w,h,mode){"
" const c=document.createElement('canvas');c.width=w;c.height=h;const x=c.getContext('2d');"
" x.fillStyle='#000';x.fillRect(0,0,w,h);"
" const s=mode==='cover'?Math.max(w/img.width,h/img.height):Math.min(w/img.width,h/img.height);"
" const dw=img.width*s,dh=img.height*s;x.drawImage(img,(w-dw)/2,(h-dh)/2,dw,dh);"
" const d=x.getImageData(0,0,w,h).data,row=(w*3+3)&~3,pix=row*h,buf=new ArrayBuffer(54+pix),v=new DataView(buf),u=new Uint8Array(buf);"
" u[0]=66;u[1]=77;v.setUint32(2,54+pix,true);v.setUint32(10,54,true);v.setUint32(14,40,true);v.setInt32(18,w,true);v.setInt32(22,h,true);v.setUint16(26,1,true);v.setUint16(28,24,true);v.setUint32(34,pix,true);"
" for(let y=0;y<h;y++){const sr=(h-1-y)*w*4,dr=54+y*row;for(let k=0;k<w;k++){u[dr+k*3]=d[sr+k*4+2];u[dr+k*3+1]=d[sr+k*4+1];u[dr+k*3+2]=d[sr+k*4];}}"
" return new Blob([buf],{type:'image/bmp'});"
"}"
"async function uploadBoot(file){"
" if(!file||busy)return;busy=true;"
" try{"
"  const url=URL.createObjectURL(file);const img=new Image();"
"  await new Promise((res,rej)=>{img.onload=res;img.onerror=()=>rej('Image illisible');img.src=url;});URL.revokeObjectURL(url);"
"  const [w,h]=$('bres').value.split('x').map(Number);const bmp=imgToBmp(img,w,h,$('bfit').value);"
"  await sendFileP('/api/bootscreen',bmp,'bbarw','bbar2');"
"  toast('Boot-Screen personnalisé installé ('+w+'×'+h+') !',1);await loadStatus();"
" }catch(e){toast('Erreur Boot-Screen : '+e,0);}finally{busy=false;}"
"}"
"async function delBoot(){if(!confirm('Supprimer le Boot-Screen personnalisé et revenir à l\\'animation ?'))return;try{await apiJson('/api/bootscreen/delete',{method:'POST'});toast('Boot-Screen réinitialisé (animation)',1);await loadStatus();}catch{toast('Suppression impossible',0);}}"
"function renderBc(){const parts=cur.split('/').filter(Boolean);let h='<a href=\"#\" onclick=\"loadDir(\\'/\\');return false\">/</a>',acc='';parts.forEach(p=>{acc+='/'+p;h+=' › <a href=\"#\" data-p=\"'+esc(acc)+'\" onclick=\"loadDir(this.dataset.p);return false\">'+esc(p)+'</a>';});$('bc').innerHTML=h;}"
"async function loadDir(p){"
" cur=p;renderBc();"
" try{"
"  const arr=await apiJson('/api/list?path='+encodeURIComponent(p));"
"  arr.sort((a,b)=>(b.dir-a.dir)||a.name.localeCompare(b.name));"
"  $('flist').innerHTML=arr.length?arr.map(x=>{"
"   const fp=joinP(p,x.name),img=!x.dir&&/\\.(bmp|png)$/i.test(x.name);"
"   return `<div class=\"row\"><div><div class=\"nm\">${x.dir?'📁 ':'📄 '}${x.dir?`<a href=\"#\" style=\"color:inherit;text-decoration:none\" data-p=\"${esc(fp)}\" onclick=\"loadDir(this.dataset.p);return false\">${esc(x.name)}</a>`:esc(x.name)}</div><div class=\"sub\">${x.dir?'Dossier':fmt(x.size)}</div></div><div class=\"acts\">${img?`<button class=\"sec sm\" data-p=\"${esc(fp)}\" onclick=\"showImg(this.dataset.p)\">Voir</button>`:''}${x.dir?`<button class=\"sec sm\" data-p=\"${esc(fp)}\" onclick=\"loadDir(this.dataset.p)\">Ouvrir</button>`:`<a class=\"btn sec sm\" href=\"/api/download?path=${encodeURIComponent(fp)}\" download=\"${esc(x.name)}\">Télécharger</a>`}<button class=\"del sm\" data-p=\"${esc(fp)}\" onclick=\"delItem(this.dataset.p,${x.dir?1:0})\">Suppr.</button></div></div>`;"
"  }).join(''):'<div class=\"sub\">Dossier vide.</div>';"
" }catch{toast('Erreur de lecture du dossier',0);}"
"}"
"function goUp(){if(cur==='/')return;const i=cur.lastIndexOf('/');loadDir(i<=0?'/':cur.slice(0,i));}"
"function showImg(fp){$('mref').style.display='none';$('mshots').style.display='none';$('mpng').style.display='none';$('mbmp').style.display='none';$('mimg').style.display='block';$('mimg').src='/api/download?path='+encodeURIComponent(fp)+'&t='+Date.now();$('mcap').textContent=fp;$('mod').classList.add('on');}"
"function openShots(){$('mod').classList.remove('on');setTab('files');loadDir('/screenshots');}"
"async function takeShot(){$('mref').style.display='inline-flex';$('mshots').style.display='inline-flex';$('mpng').style.display='none';$('mbmp').style.display='none';$('mimg').style.display='none';$('mimg').removeAttribute('src');$('mcap').textContent='Capture en cours (854×480)…';$('mod').classList.add('on');try{const ctrl=new AbortController();const tm=setTimeout(()=>ctrl.abort(),6000);const r=await fetch('/api/screenshot?t='+Date.now(),{signal:ctrl.signal});clearTimeout(tm);if(!r.ok)throw new Error('HTTP '+r.status);const blob=await r.blob();if(shotUrl)URL.revokeObjectURL(shotUrl);shotUrl=URL.createObjectURL(blob);const d=new Date(),p=n=>String(n).padStart(2,'0'),ts=d.getFullYear()+p(d.getMonth()+1)+p(d.getDate())+'-'+p(d.getHours())+p(d.getMinutes())+p(d.getSeconds());$('mimg').src=shotUrl;$('mimg').style.display='block';$('mpng').style.display='inline-flex';$('mbmp').style.display='inline-flex';$('mbmp').href=shotUrl;$('mbmp').download='gamepad-'+ts+'.bmp';$('mcap').textContent='Capture directe GamePad (854×480) — '+d.toLocaleTimeString();}catch{$('mimg').style.display='none';$('mcap').innerHTML='Capture directe indisponible : une application est lancée sur le GamePad (le serveur web tourne uniquement dans le Homebrew Menu).<br><br><b>Astuce universelle :</b> appuyez sur <b>L + R + SELECT (-)</b> dans n\\'importe quelle app pour sauvegarder une capture dans <code>/screenshots/</code>, puis ouvrez <b>Dossier /screenshots</b> au retour au Menu.';toast('App en cours — utilisez L + R + SELECT (-)',0);}}"
"function dlShotPng(){const im=$('mimg');if(!im.naturalWidth){toast('Image non prête',0);return;}const c=document.createElement('canvas');c.width=im.naturalWidth;c.height=im.naturalHeight;c.getContext('2d').drawImage(im,0,0);const a=document.createElement('a');const d=new Date(),p=n=>String(n).padStart(2,'0');a.download='gamepad-'+d.getFullYear()+p(d.getMonth()+1)+p(d.getDate())+'-'+p(d.getHours())+p(d.getMinutes())+p(d.getSeconds())+'.png';a.href=c.toDataURL('image/png');a.click();toast('Capture PNG téléchargée !',1);}"
"function sendFileP(url,file,barW,bar,onp){return new Promise((res,rej)=>{$(barW).style.display='block';$(bar).style.width='0%';const t0=Date.now(),x=new XMLHttpRequest();x.open('POST',url);x.upload.onprogress=e=>{if(e.lengthComputable){const p=Math.round(e.loaded*100/e.total);$(bar).style.width=p+'%';if(onp){const dt=(Date.now()-t0)/1000||.1;onp(p,Math.round(e.loaded/1024/dt));}}};x.onload=()=>{$(barW).style.display='none';try{const j=JSON.parse(x.responseText);if(x.status===200&&j.ok)res(j);else rej(j.err||'Erreur '+x.status);}catch{rej('Erreur '+x.status);}};x.onerror=()=>{$(barW).style.display='none';rej('Connexion interrompue');};x.send(file);});}"
"async function installWups(list){"
" const files=Array.from(list||[]).filter(Boolean);if(!files.length||busy)return;busy=true;"
" const fid=$('ifolder').value,q=$('qlist');q.innerHTML=files.map((f,i)=>`<div class=\"qitem\" id=\"qi${i}\"><span>${esc(f.name)} (${fmt(f.size)})</span><span class=\"sub\" id=\"qs${i}\">En attente</span></div>`).join('');"
" let okc=0;"
" try{for(let i=0;i<files.length;i++){const qs=$('qs'+i);qs.textContent='Envoi…';try{const u='/api/install'+(Number(fid)>=0?'?folder='+fid:'');const j=await sendFileP(u,files[i],'wbarw','wbar',(p,sp)=>qs.textContent=p+'% ('+sp+' Ko/s)');qs.textContent='Installé';qs.style.color='var(--ok)';okc++;}catch(e){qs.textContent='Erreur : '+e;qs.style.color='var(--err)';toast('Erreur sur '+files[i].name,0);break;}}"
" if(okc===files.length)toast(okc>1?okc+' applications installées !':'Application installée !',1);}finally{busy=false;}"
" await refreshAll();setTimeout(loadStatus,1300);"
"}"
"$('wupf').onchange=e=>{installWups(e.target.files);e.target.value='';};"
"const dz=$('dz');dz.ondragover=e=>{e.preventDefault();dz.classList.add('on');};dz.ondragleave=()=>dz.classList.remove('on');"
"dz.ondrop=e=>{e.preventDefault();dz.classList.remove('on');installWups(e.dataTransfer.files);};"
"$('bootf').onchange=e=>{if(e.target.files[0])uploadBoot(e.target.files[0]);e.target.value='';};"
"const bdz=$('bdz');bdz.ondragover=e=>{e.preventDefault();bdz.classList.add('on');};bdz.ondragleave=()=>bdz.classList.remove('on');"
"bdz.ondrop=e=>{e.preventDefault();bdz.classList.remove('on');if(e.dataTransfer.files[0])uploadBoot(e.dataTransfer.files[0]);};"
"$('upf').onchange=async e=>{const files=Array.from(e.target.files||[]);e.target.value='';if(!files.length||busy)return;busy=true;try{for(const f of files){await sendFileP('/api/upload?path='+encodeURIComponent(joinP(cur,f.name)),f,'ubarw','ubar');}toast(files.length>1?files.length+' fichiers envoyés !':'Fichier envoyé !',1);}catch(err){toast(String(err),0);}finally{busy=false;}await refreshAll();};"
"async function mkDir(){const n=prompt('Nom du nouveau dossier :');if(!n)return;try{await apiJson('/api/mkdir?path='+encodeURIComponent(joinP(cur,n.trim())),{method:'POST'});toast('Dossier créé',1);await loadDir(cur);}catch{toast('Création impossible',0);}}"
"async function delItem(fp,isDir){if(!confirm('Supprimer '+fp+(isDir?' et tout son contenu ?':' ?')))return;try{await apiJson('/api/delete?path='+encodeURIComponent(fp),{method:'POST'});if(S&&fp.startsWith('/apps/')){S.apps=S.apps.filter(a=>a.path!==fp&&!a.path.startsWith(fp+'/'));$('appc').textContent=S.apps.length;renderFolders();renderApps();}toast('Supprimé : '+fp,1);await loadDir(cur);setTimeout(loadStatus,1300);}catch{toast('Suppression impossible',0);}}"
"async function refreshAll(){await loadStatus();await loadDir(cur);}"
"refreshAll();"
"</script></body></html>";

/* ---- Helpers */
static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static void url_decode(const char *src, char *dst, int cap) {
    int o = 0;
    while (*src && o + 1 < cap) {
        if (*src == '%' && src[1] && src[2]) {
            int a = hexval(src[1]), b = hexval(src[2]);
            if (a >= 0 && b >= 0) { dst[o++] = (char)((a << 4) | b); src += 3; continue; }
        }
        dst[o++] = *src++;
    }
    dst[o] = 0;
}
static int norm_path(const char *in, char *out, int cap) {
    int o = 0; out[0] = 0;
    for (const char *p = in; *p; ) {
        while (*p == '/') p++;
        const char *q = p; while (*q && *q != '/') q++;
        int k = (int)(q - p);
        if (k == 1 && p[0] == '.') {}
        else if (k == 2 && p[0] == '.' && p[1] == '.') { while (o > 0 && out[--o] != '/') {} out[o] = 0; }
        else if (k) { if (o + 1 + k >= cap) return 0; out[o++] = '/'; memcpy(out + o, p, (size_t)k); o += k; out[o] = 0; }
        p = q;
    }
    if (!o) { out[0] = '/'; out[1] = 0; }
    return 1;
}
static int path_hidden(const char *p) { return !strncmp(p, "/config", 7) && (!p[7] || p[7] == '/'); }
static int path_protected_dir(const char *p) {
    return !strcmp(p, "/") || !strcmp(p, "/apps") || !strcmp(p, "/save") || path_hidden(p);
}
static int is_app_target(const char *p) {
    if (strncmp(p, "/apps/", 6) != 0 || !p[6]) return 0;
    const char *sub = strchr(p + 6, '/');
    if (!sub) return 1;
    size_t l = strlen(p);
    return l >= 4 && !strcasecmp(p + l - 4, ".wup");
}
static void query_param(const char *target, const char *key, char *out, int cap) {
    out[0] = 0;
    const char *q = strchr(target, '?');
    if (!q) return;
    q++;
    size_t kl = strlen(key);
    while (*q) {
        const char *amp = strchr(q, '&');
        size_t len = amp ? (size_t)(amp - q) : strlen(q);
        if (len > kl && !strncmp(q, key, kl) && q[kl] == '=') {
            char raw[256]; size_t vl = len - kl - 1;
            if (vl >= sizeof raw) vl = sizeof raw - 1;
            memcpy(raw, q + kl + 1, vl); raw[vl] = 0;
            url_decode(raw, out, cap);
            return;
        }
        if (!amp) break;
        q = amp + 1;
    }
}
static int json_esc(char *dst, int cap, const char *s) {
    int o = 0;
    for (; *s && o + 2 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { dst[o++] = '\\'; dst[o++] = (char)c; }
        else if (c >= 0x20) dst[o++] = (char)c;
    }
    dst[o] = 0;
    return o;
}
static void slug_name(char *o, const char *name) {
    int k = 0, prev_u = 1;
    for (int i = 0; name[i] && k < 31; i++) {
        unsigned char c = (unsigned char)name[i];
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            o[k++] = (char)c; prev_u = 0;
        } else if (c >= 'A' && c <= 'Z') {
            o[k++] = (char)(c + 32); prev_u = 0;
        } else if (!prev_u) {
            o[k++] = '_'; prev_u = 1;
        }
    }
    while (k > 0 && o[k - 1] == '_') k--;
    if (!k) o[k++] = 'a';
    o[k] = 0;
}
static int rm_tree(const char *path, int lvl) {
    if (lvl >= 8 || !strcmp(path, "/") || path_hidden(path)) return -1;
    struct lfs_info st;
    if (lfs_stat(&fs_lfs, path, &st)) return -1;
    if (st.type == LFS_TYPE_DIR) {
        for (;;) {
            lfs_dir_t d; struct lfs_info inf; char ch[HTTP_PATHN]; int found = 0;
            if (lfs_dir_open(&fs_lfs, &d, path)) return -1;
            while (lfs_dir_read(&fs_lfs, &d, &inf) > 0) {
                if (!strcmp(inf.name, ".") || !strcmp(inf.name, "..")) continue;
                snprintf(ch, sizeof ch, "%s/%s", path, inf.name);
                found = 1; break;
            }
            lfs_dir_close(&fs_lfs, &d);
            if (!found) break;
            if (rm_tree(ch, lvl + 1)) return -1;
        }
    }
    return lfs_remove(&fs_lfs, path);
}
static const char *mime_of(const char *p) {
    size_t l = strlen(p);
    if (l >= 4 && !strcasecmp(p + l - 4, ".bmp")) return "image/bmp";
    if (l >= 4 && !strcasecmp(p + l - 4, ".png")) return "image/png";
    if (l >= 5 && !strcasecmp(p + l - 5, ".json")) return "application/json; charset=utf-8";
    if (l >= 4 && (!strcasecmp(p + l - 4, ".txt") || !strcasecmp(p + l - 4, ".log"))) return "text/plain; charset=utf-8";
    if (l >= 3 && !strcasecmp(p + l - 3, ".ir")) return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

/* ---- Connection helpers */
static void hconn_close_file(hconn_t *c) {
    if (c->fopen) { lfs_file_close(&fs_lfs, &c->f); c->fopen = 0; }
}
static void hconn_drop(hconn_t *c) {
    hconn_close_file(c);
    hbuf_release(c);
    if (c->pcb) {
        tcp_arg(c->pcb, 0); tcp_recv(c->pcb, 0); tcp_err(c->pcb, 0);
        if (tcp_close(c->pcb) != ERR_OK) tcp_abort(c->pcb);
        c->pcb = 0;
    }
    if (c->pend) { pbuf_free(c->pend); c->pend = 0; }
    memset(c, 0, sizeof *c);
    c->buf_idx = -1;
}
static void hconn_finish_reply(hconn_t *c) {
    hconn_close_file(c);
    hbuf_release(c);
    if (c->keep_alive && !c->fin && !c->dead && c->reqs < 50) {
        /* Reuse the TCP socket for the next HTTP/1.1 request (no TIME_WAIT churn!) */
        c->st = ST_HDR;
        c->hdr_n = 0;
        c->is_install = 0;
        c->is_boot = 0;
        c->content_len = 0;
        c->body_got = 0;
        c->rhdr_len = c->rhdr_off = 0;
        c->mem_ptr = 0; c->mem_len = c->mem_off = 0;
        c->xfer_n = c->xfer_off = 0;
        c->last_ms = sys_now();
    } else {
        c->st = ST_CLOSING;
        c->close_ms = sys_now();
    }
}
static int hconn_recv(hconn_t *c, void *buf, int max) {
    int n = 0;
    while (c->pend && n < max) {
        struct pbuf *q = c->pend;
        u16_t k = (u16_t)(max - n < (int)q->tot_len ? max - n : (int)q->tot_len);
        pbuf_copy_partial(q, (u8 *)buf + n, k, 0);
        n += k;
        c->pend = k == q->tot_len ? (pbuf_free(q), (struct pbuf *)0) : pbuf_free_header(q, k);
        if (c->pcb) tcp_recved(c->pcb, k);
    }
    return n ? n : (c->fin || c->dead) ? -1 : 0;
}
static int hconn_room(hconn_t *c) {
    if (!c->pcb || tcp_sndqueuelen(c->pcb) >= TCP_SND_QUEUELEN - 3) return 0;
    return (int)tcp_sndbuf(c->pcb);
}
static void hconn_prep_hdr(hconn_t *c, int code, const char *ct, u32 blen) {
    const char *st = code == 200 ? "OK" : code == 400 ? "Bad Request" : code == 403 ? "Forbidden" :
        code == 404 ? "Not Found" : code == 409 ? "Conflict" : code == 413 ? "Payload Too Large" :
        code == 503 ? "Service Unavailable" : "Error";
    if (code >= 400) c->keep_alive = 0;
    c->rhdr_len = snprintf(c->rhdr, sizeof c->rhdr,
        "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: %s\r\n%sCache-Control: no-store\r\n\r\n",
        code, st, ct, (unsigned)blen,
        c->keep_alive ? "keep-alive" : "close",
        c->keep_alive ? "Keep-Alive: timeout=15, max=50\r\n" : "");
    if (c->rhdr_len < 0) c->rhdr_len = 0;
    if (c->rhdr_len >= (int)sizeof c->rhdr) c->rhdr_len = (int)sizeof c->rhdr - 1;
    c->rhdr_off = 0;
}
static void hconn_reply_mem(hconn_t *c, int code, const char *ct, const void *body, u32 blen) {
    hconn_prep_hdr(c, code, ct, blen);
    c->mem_ptr = (const u8 *)body;
    c->mem_len = blen;
    c->mem_off = 0;
    c->st = ST_SEND_MEM;
}
static void hconn_reply_json(hconn_t *c, int code, const char *json) {
    hbuf_release(c);
    int n = snprintf(c->tiny, sizeof c->tiny, "%s", json);
    if (n < 0) n = 0; if (n >= (int)sizeof c->tiny) n = (int)sizeof c->tiny - 1;
    hconn_reply_mem(c, code, "application/json; charset=utf-8", c->tiny, (u32)n);
}

/* ---- Request dispatch */
static void handle_status(hconn_t *c) {
    char *o = hbuf_acquire(c);
    if (!o) { hconn_reply_json(c, 503, "{\"err\":\"busy\"}"); return; }
    int cap = HBUF_CAP, n = 0;
    char e_fw[64], e_ss[64];
    unsigned fsz = 0, fus = 0;
    fs_cache_get(&fsz, &fus);
    if (!M.firmware) {
        static char fw_once[32];
        uint32_t v = 0;
        if (!fs_flash_read(0x100070, &v, 4)) snprintf(fw_once, sizeof fw_once, "%08x (rev 7677)", (unsigned)v);
        else snprintf(fw_once, sizeof fw_once, "Inconnu");
        M.firmware = fw_once;
    }
    json_esc(e_fw, sizeof e_fw, M.firmware);
    json_esc(e_ss, sizeof e_ss, M.cfg.ssid);
    int w = snprintf(o, (size_t)cap,
        "{\"version\":\"%s\",\"firmware\":\"%s\",\"ip\":\"%s\",\"ssid\":\"%s\",\"battery\":%d,\"charging\":%d,\"ac\":%d,"
        "\"headphones\":%d,\"fs_used_kb\":%u,\"fs_size_kb\":%u,\"boot_custom\":%d,\"boot_on\":%d,\"boot_style\":%d,\"boot_dur\":%d,\"folders\":[",
        MENU_VERSION, e_fw, M.ip, e_ss, M.power.percent, M.power.charging ? 1 : 0, M.power.ac ? 1 : 0,
        M.power.headphones ? 1 : 0, fus, fsz, bootscreen_has_custom() ? 1 : 0, M.cfg.boot_off ? 0 : 1,
        bootscreen_style_get(), bootscreen_dur_get());
    if (w < 0 || w >= cap - 32) { hconn_reply_json(c, 500, "{\"err\":\"overflow\"}"); return; }
    n = w;
    for (int f = 0; f < FOLDERS_COUNT; f++) {
        const folder_info_t *fi = folder_info(f);
        char item[96];
        int il = snprintf(item, sizeof item, "%s{\"id\":%d,\"name\":\"%s\",\"color\":\"#%06x\"}",
            f ? "," : "", f, fi->name, (unsigned)fi->color);
        if (il < 0 || il >= (int)sizeof item || n + il + 16 >= cap) break;
        memcpy(o + n, item, (size_t)il); n += il;
    }
    static const char mid[] = "],\"apps\":[";
    memcpy(o + n, mid, sizeof mid - 1); n += (int)(sizeof mid - 1);
    for (int i = 0; i < apps_count; i++) {
        char en[64], ev[32], ea[64], ep[128], item[360];
        json_esc(en, sizeof en, apps_list[i].name);
        json_esc(ev, sizeof ev, apps_list[i].version);
        json_esc(ea, sizeof ea, apps_list[i].author);
        json_esc(ep, sizeof ep, apps_list[i].path);
        int fid = folders_get_app(apps_list[i].path, apps_list[i].name);
        int il = snprintf(item, sizeof item, "%s{\"name\":\"%s\",\"version\":\"%s\",\"author\":\"%s\",\"path\":\"%s\",\"folder\":%d}",
            i ? "," : "", en, ev, ea, ep, fid);
        if (il < 0 || il >= (int)sizeof item || n + il + 4 >= cap) break;
        memcpy(o + n, item, (size_t)il); n += il;
    }
    o[n++] = ']'; o[n++] = '}'; o[n] = 0;
    hconn_reply_mem(c, 200, "application/json; charset=utf-8", o, (u32)n);
}
static void handle_list(hconn_t *c) {
    char raw[HTTP_PATHN], p[HTTP_PATHN];
    query_param(c->target, "path", raw, sizeof raw);
    if (!norm_path(raw[0] ? raw : "/", p, sizeof p) || path_hidden(p)) { hconn_reply_json(c, 403, "{\"err\":\"forbidden\"}"); return; }
    lfs_dir_t d; struct lfs_info inf;
    if (!M.fs_ok || lfs_dir_open(&fs_lfs, &d, p)) { hconn_reply_json(c, 404, "{\"err\":\"not found\"}"); return; }
    char *o = hbuf_acquire(c);
    if (!o) { lfs_dir_close(&fs_lfs, &d); hconn_reply_json(c, 503, "{\"err\":\"busy\"}"); return; }
    int cap = HBUF_CAP, n = 0, first = 1;
    o[n++] = '[';
    while (lfs_dir_read(&fs_lfs, &d, &inf) > 0) {
        if (!strcmp(inf.name, ".") || !strcmp(inf.name, "..")) continue;
        if (!strcmp(p, "/") && !strcmp(inf.name, "config")) continue;
        char en[128], item[192];
        json_esc(en, sizeof en, inf.name);
        int il = snprintf(item, sizeof item, "%s{\"name\":\"%s\",\"dir\":%d,\"size\":%u}",
            first ? "" : ",", en, inf.type == LFS_TYPE_DIR ? 1 : 0, (unsigned)inf.size);
        if (il < 0 || il >= (int)sizeof item || n + il + 2 >= cap) break;
        memcpy(o + n, item, (size_t)il); n += il;
        first = 0;
    }
    lfs_dir_close(&fs_lfs, &d);
    o[n++] = ']'; o[n] = 0;
    hconn_reply_mem(c, 200, "application/json; charset=utf-8", o, (u32)n);
}
static void handle_download(hconn_t *c) {
    char raw[HTTP_PATHN], p[HTTP_PATHN];
    query_param(c->target, "path", raw, sizeof raw);
    if (!raw[0] || !norm_path(raw, p, sizeof p) || path_hidden(p)) { hconn_reply_json(c, 403, "{\"err\":\"forbidden\"}"); return; }
    struct lfs_info st;
    if (!M.fs_ok || lfs_stat(&fs_lfs, p, &st) || st.type == LFS_TYPE_DIR) { hconn_reply_json(c, 404, "{\"err\":\"not found\"}"); return; }
    memset(&c->fcfg, 0, sizeof c->fcfg); c->fcfg.buffer = c->fbuf;
    if (lfs_file_opencfg(&fs_lfs, &c->f, p, LFS_O_RDONLY, &c->fcfg)) { hconn_reply_json(c, 500, "{\"err\":\"open failed\"}"); return; }
    c->fopen = 1; c->xfer_n = c->xfer_off = 0;
    hconn_prep_hdr(c, 200, mime_of(p), (u32)st.size);
    c->st = ST_SEND_FILE;
}
static void handle_bootscreen_get(hconn_t *c) {
    struct lfs_info st;
    if (!M.fs_ok || !bootscreen_has_custom() || lfs_stat(&fs_lfs, BOOTSCREEN_PATH, &st) || st.type == LFS_TYPE_DIR) {
        hconn_reply_json(c, 404, "{\"err\":\"none\"}"); return;
    }
    memset(&c->fcfg, 0, sizeof c->fcfg); c->fcfg.buffer = c->fbuf;
    if (lfs_file_opencfg(&fs_lfs, &c->f, BOOTSCREEN_PATH, LFS_O_RDONLY, &c->fcfg)) {
        hconn_reply_json(c, 500, "{\"err\":\"open failed\"}"); return;
    }
    c->fopen = 1; c->xfer_n = c->xfer_off = 0;
    hconn_prep_hdr(c, 200, "image/bmp", (u32)st.size);
    c->st = ST_SEND_FILE;
}
static void put_le16(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void put_le32(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static void handle_screenshot(hconn_t *c) {
    char *buf = hbuf_acquire(c);
    if (!buf) { hconn_reply_json(c, 503, "{\"err\":\"busy\"}"); return; }
    /* Capture the currently displayed hardware front framebuffer */
    const px_t *shown = (const px_t *)WUPK->screen_shown();
    c->shot_fb = shown ? shown : ((gfx_fb() == (const px_t *)WUP_FB0) ? (const px_t *)WUP_FB1 : (const px_t *)WUP_FB0);
    c->shot_y = GFX_H - 1;
    u8 *h = (u8 *)buf;
    memset(h, 0, 54);
    h[0] = 'B'; h[1] = 'M';
    put_le32(h + 2,  SHOT_BMP_BYTES);
    put_le32(h + 10, 54);
    put_le32(h + 14, 40);
    put_le32(h + 18, (u32)GFX_W);
    put_le32(h + 22, (u32)GFX_H);
    put_le16(h + 26, 1);
    put_le16(h + 28, 24);
    put_le32(h + 34, SHOT_PIX_BYTES);
    c->xfer_n = 54;
    c->xfer_off = 0;
    hconn_prep_hdr(c, 200, "image/bmp", SHOT_BMP_BYTES);
    c->st = ST_SEND_SHOT;
}
static void start_upload_raw(hconn_t *c, const char *dst, int is_install, int is_boot, const char *extra, int extra_n) {
    if (!M.fs_ok || (!is_boot && path_hidden(dst))) { hconn_reply_json(c, 403, "{\"err\":\"forbidden\"}"); return; }
    if (c->content_len == 0) { hconn_reply_json(c, 400, "{\"err\":\"empty body\"}"); return; }
    if (c->content_len > 16u * 1024u * 1024u) {
        hconn_reply_json(c, 413, "{\"ok\":false,\"err\":\"Fichier trop volumineux\"}"); return;
    }
    if (is_boot && (c->content_len < 54 || c->content_len > BOOTSCREEN_MAX_BYTES)) {
        hconn_reply_json(c, 400, "{\"ok\":false,\"err\":\"Taille BMP invalide (max 1,25 Mo)\"}"); return;
    }
    for (int i = 0; i < HTTP_NCONN; i++) {
        if (&hc[i] != c && hc[i].used && hc[i].st == ST_UP_BODY &&
            ((is_install && hc[i].is_install) || (is_boot && hc[i].is_boot) || !strcmp(hc[i].path, dst))) {
            hconn_reply_json(c, 409, "{\"ok\":false,\"err\":\"Un autre envoi est déjà en cours\"}"); return;
        }
    }
    unsigned fsz = 0, fus = 0;
    fs_cache_get(&fsz, &fus);
    if (fsz > 0) {
        u32 free_kb = fsz > fus ? (fsz - fus) : 0;
        u32 need_kb = (c->content_len + 1023u) / 1024u;
        if (need_kb > free_kb) {
            fs_cache_invalidate();
            fs_cache_get(&fsz, &fus);
            free_kb = fsz > fus ? (fsz - fus) : 0;
        }
        if (fsz > 0 && need_kb > free_kb + 32u) {
            hconn_reply_json(c, 413, "{\"ok\":false,\"err\":\"Espace Flash insuffisant\"}"); return;
        }
    }
    if (is_install) lfs_mkdir(&fs_lfs, "/apps");
    if (is_boot) lfs_mkdir(&fs_lfs, "/config");
    memset(&c->fcfg, 0, sizeof c->fcfg); c->fcfg.buffer = c->fbuf;
    if (lfs_file_opencfg(&fs_lfs, &c->f, dst, LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC, &c->fcfg)) {
        hconn_reply_json(c, 500, "{\"err\":\"cannot write\"}"); return;
    }
    c->fopen = 1;
    snprintf(c->path, sizeof c->path, "%s", dst);
    c->is_install = is_install;
    c->is_boot = is_boot;
    c->body_got = 0;
    if (extra_n > 0) {
        u32 take = (u32)extra_n < c->content_len ? (u32)extra_n : c->content_len;
        if (lfs_file_write(&fs_lfs, &c->f, extra, take) != (lfs_ssize_t)take) {
            hconn_close_file(c); lfs_remove(&fs_lfs, dst);
            hconn_reply_json(c, 500, "{\"ok\":false,\"err\":\"Flash pleine\"}"); return;
        }
        c->body_got += take;
    }
    c->st = ST_UP_BODY;
}
static void start_upload(hconn_t *c, const char *dst, int is_install, const char *extra, int extra_n) {
    start_upload_raw(c, dst, is_install, 0, extra, extra_n);
}
static void finish_upload(hconn_t *c) {
    hconn_close_file(c);
    fs_cache_invalidate();
    if (c->is_boot) {
        int bw = 0, bh = 0;
        if (!bootscreen_validate_bmp(c->path, &bw, &bh)) {
            lfs_remove(&fs_lfs, c->path);
            hconn_reply_json(c, 400, "{\"ok\":false,\"err\":\"BMP 24 bits non compressé requis (max 854x480)\"}");
            return;
        }
        lfs_remove(&fs_lfs, BOOTSCREEN_PATH);
        if (lfs_rename(&fs_lfs, c->path, BOOTSCREEN_PATH)) {
            lfs_remove(&fs_lfs, c->path);
            hconn_reply_json(c, 500, "{\"ok\":false,\"err\":\"Erreur d'enregistrement\"}");
            return;
        }
        char resp[160];
        snprintf(resp, sizeof resp, "{\"ok\":true,\"w\":%d,\"h\":%d,\"msg\":\"Boot-Screen installé !\"}", bw, bh);
        hconn_reply_json(c, 200, resp);
        return;
    }
    if (c->is_install) {
        wup_hdr_t w;
        if (fs_read(c->path, 0, &w, WUP_HDR_V2) != WUP_HDR_V2 || w.magic != WUP_MAGIC) {
            lfs_remove(&fs_lfs, c->path);
            hconn_reply_json(c, 400, "{\"ok\":false,\"err\":\"Fichier .wup invalide\"}");
            return;
        }
        w.name[31] = 0;
        char sl[32], dir[64], dst[112], en[64];
        slug_name(sl, w.name);
        snprintf(dir, sizeof dir, "/apps/%s", sl);
        lfs_mkdir(&fs_lfs, dir);
        snprintf(dst, sizeof dst, "/apps/%s/%s.wup", sl, sl);
        lfs_remove(&fs_lfs, dst);
        if (lfs_rename(&fs_lfs, c->path, dst)) {
            lfs_remove(&fs_lfs, c->path);
            hconn_reply_json(c, 500, "{\"ok\":false,\"err\":\"Erreur d'enregistrement\"}");
            return;
        }
        if (c->install_folder >= 0 && c->install_folder < FOLDERS_COUNT)
            folders_set_app(dst, c->install_folder);
        h_apps_dirty = 1;
        json_esc(en, sizeof en, w.name);
        char resp[220];
        snprintf(resp, sizeof resp, "{\"ok\":true,\"msg\":\"%s installé ! (%s)\"}", en, dst);
        hconn_reply_json(c, 200, resp);
    } else {
        if (!strncmp(c->path, "/apps", 5)) h_apps_dirty = 1;
        char ep[160], resp[220];
        json_esc(ep, sizeof ep, c->path);
        snprintf(resp, sizeof resp, "{\"ok\":true,\"msg\":\"Enregistré : %s\"}", ep);
        hconn_reply_json(c, 200, resp);
    }
}
static void handle_request(hconn_t *c, int hdr_end) {
    c->reqs++;
    /* Parse "METHOD TARGET HTTP/1.x" */
    char *sp1 = strchr(c->hdr, ' ');
    if (!sp1 || sp1 - c->hdr >= (int)sizeof c->method) { hconn_reply_json(c, 400, "{\"err\":\"bad request\"}"); return; }
    memcpy(c->method, c->hdr, (size_t)(sp1 - c->hdr)); c->method[sp1 - c->hdr] = 0;
    char *sp2 = strchr(sp1 + 1, ' ');
    if (!sp2 || sp2 - (sp1 + 1) >= (int)sizeof c->target) { hconn_reply_json(c, 400, "{\"err\":\"bad target\"}"); return; }
    memcpy(c->target, sp1 + 1, (size_t)(sp2 - (sp1 + 1))); c->target[sp2 - (sp1 + 1)] = 0;

    /* Default keep-alive for HTTP/1.1, close for HTTP/1.0 */
    c->keep_alive = !strncmp(sp2 + 1, "HTTP/1.1", 8) ? 1 : 0;

    /* Extract Content-Length & Connection headers */
    c->content_len = 0;
    for (char *p = c->hdr; p < c->hdr + hdr_end; ) {
        char *nl = strstr(p, "\r\n"); if (!nl) break;
        if (!strncasecmp(p, "Content-Length:", 15)) {
            const char *v = p + 15; while (*v == ' ') v++;
            uint64_t n = 0;
            while (*v >= '0' && *v <= '9') {
                n = n * 10u + (uint64_t)(*v - '0');
                if (n > 0x10000000ull) { n = 0x10000000ull; break; }
                v++;
            }
            c->content_len = (u32)n;
        } else if (!strncasecmp(p, "Connection:", 11)) {
            const char *v = p + 11; while (*v == ' ') v++;
            if (!strncasecmp(v, "close", 5)) c->keep_alive = 0;
            else if (!strncasecmp(v, "keep-alive", 10)) c->keep_alive = 1;
        }
        p = nl + 2;
    }

    int extra_n = c->hdr_n - hdr_end;
    const char *extra = c->hdr + hdr_end;

    if (!strcmp(c->method, "GET")) {
        if (!strcmp(c->target, "/") || !strncmp(c->target, "/?", 2))
            hconn_reply_mem(c, 200, "text/html; charset=utf-8", INDEX_HTML, (u32)(sizeof INDEX_HTML - 1));
        else if (!strcmp(c->target, "/favicon.ico"))
            hconn_reply_mem(c, 200, "image/x-icon", FAVICON_ICO, (u32)sizeof FAVICON_ICO);
        else if (!strcmp(c->target, "/api/status")) handle_status(c);
        else if (!strcmp(c->target, "/api/screenshot") || !strncmp(c->target, "/api/screenshot?", 16)) handle_screenshot(c);
        else if (!strcmp(c->target, "/api/bootscreen") || !strncmp(c->target, "/api/bootscreen?", 16)) handle_bootscreen_get(c);
        else if (!strncmp(c->target, "/api/list", 9)) handle_list(c);
        else if (!strncmp(c->target, "/api/download", 13)) handle_download(c);
        else hconn_reply_json(c, 404, "{\"err\":\"not found\"}");
        return;
    }
    if (!strcmp(c->method, "POST")) {
        if (!strcmp(c->target, "/api/bootscreen") || !strncmp(c->target, "/api/bootscreen?", 16)) {
            start_upload_raw(c, BOOTSCREEN_TMP, 0, 1, extra, extra_n);
            if (c->st == ST_UP_BODY && c->body_got >= c->content_len) finish_upload(c);
            return;
        }
        if (!strcmp(c->target, "/api/bootscreen/delete")) {
            if (M.fs_ok) { lfs_remove(&fs_lfs, BOOTSCREEN_PATH); fs_cache_invalidate(); }
            hconn_reply_json(c, 200, "{\"ok\":true}");
            return;
        }
        if (!strncmp(c->target, "/api/bootscreen/style", 21)) {
            char sraw[16], craw[8];
            query_param(c->target, "style", sraw, sizeof sraw);
            query_param(c->target, "clear", craw, sizeof craw);
            int st = (sraw[0] >= '0' && sraw[0] <= '9') ? (sraw[0] - '0') : -1;
            if (st < 0 || st >= BOOTSCREEN_STYLE_COUNT) {
                hconn_reply_json(c, 400, "{\"ok\":false,\"err\":\"invalid style\"}"); return;
            }
            bootscreen_style_set(st);
            if (craw[0] == '1' && M.fs_ok) { lfs_remove(&fs_lfs, BOOTSCREEN_PATH); fs_cache_invalidate(); }
            hconn_reply_json(c, 200, "{\"ok\":true}");
            return;
        }
        if (!strncmp(c->target, "/api/bootscreen/dur", 19)) {
            char draw[16];
            query_param(c->target, "dur", draw, sizeof draw);
            int dm = (draw[0] >= '0' && draw[0] <= '9') ? (draw[0] - '0') : -1;
            if (dm < 0 || dm >= BOOTSCREEN_DUR_COUNT) {
                hconn_reply_json(c, 400, "{\"ok\":false,\"err\":\"invalid dur\"}"); return;
            }
            bootscreen_dur_set(dm);
            hconn_reply_json(c, 200, "{\"ok\":true}");
            return;
        }
        if (!strcmp(c->target, "/api/install") || !strncmp(c->target, "/api/install?", 13)) {
            char fraw[16];
            query_param(c->target, "folder", fraw, sizeof fraw);
            c->install_folder = (fraw[0] >= '0' && fraw[0] <= '9') ? (fraw[0] - '0') : -1;
            start_upload(c, "/apps/.http_tmp.wup", 1, extra, extra_n);
            if (c->st == ST_UP_BODY && c->body_got >= c->content_len) finish_upload(c);
            return;
        }
        if (!strncmp(c->target, "/api/folder", 11)) {
            char raw[HTTP_PATHN], p[HTTP_PATHN], fraw[24];
            query_param(c->target, "path", raw, sizeof raw);
            query_param(c->target, "folder", fraw, sizeof fraw);
            if (!raw[0] || !norm_path(raw, p, sizeof p) || path_hidden(p)) {
                hconn_reply_json(c, 403, "{\"ok\":false,\"err\":\"forbidden\"}"); return;
            }
            int fid = (fraw[0] >= '0' && fraw[0] <= '9' && !fraw[1]) ? (fraw[0] - '0') : folder_from_name(fraw);
            if (fid < 0 || fid >= FOLDERS_COUNT) {
                hconn_reply_json(c, 400, "{\"ok\":false,\"err\":\"invalid folder\"}"); return;
            }
            folders_set_app(p, fid);
            h_apps_dirty = 1;
            hconn_reply_json(c, 200, "{\"ok\":true}");
            return;
        }
        if (!strncmp(c->target, "/api/upload", 11)) {
            char raw[HTTP_PATHN], p[HTTP_PATHN];
            query_param(c->target, "path", raw, sizeof raw);
            if (!raw[0] || !norm_path(raw, p, sizeof p) || !strcmp(p, "/") || path_hidden(p)) {
                hconn_reply_json(c, 403, "{\"err\":\"forbidden\"}"); return;
            }
            start_upload(c, p, 0, extra, extra_n);
            if (c->st == ST_UP_BODY && c->body_got >= c->content_len) finish_upload(c);
            return;
        }
        if (!strncmp(c->target, "/api/mkdir", 10)) {
            char raw[HTTP_PATHN], p[HTTP_PATHN];
            query_param(c->target, "path", raw, sizeof raw);
            if (!raw[0] || !norm_path(raw, p, sizeof p) || !strcmp(p, "/") || path_hidden(p)) {
                hconn_reply_json(c, 403, "{\"err\":\"forbidden\"}"); return;
            }
            if (!M.fs_ok || lfs_mkdir(&fs_lfs, p)) hconn_reply_json(c, 500, "{\"ok\":false,\"err\":\"mkdir failed\"}");
            else { fs_cache_invalidate(); hconn_reply_json(c, 200, "{\"ok\":true}"); }
            return;
        }
        if (!strncmp(c->target, "/api/delete", 11)) {
            char raw[HTTP_PATHN], p[HTTP_PATHN];
            query_param(c->target, "path", raw, sizeof raw);
            if (!raw[0] || !norm_path(raw, p, sizeof p) || path_protected_dir(p)) {
                hconn_reply_json(c, 403, "{\"err\":\"forbidden\"}"); return;
            }
            if (!M.fs_ok || rm_tree(p, 0)) hconn_reply_json(c, 500, "{\"ok\":false,\"err\":\"delete failed\"}");
            else {
                fs_cache_invalidate();
                if (is_app_target(p)) {
                    folders_forget_app(p);
                    catalog_forget_app(p);
                    h_apps_dirty = 1;
                }
                hconn_reply_json(c, 200, "{\"ok\":true}");
            }
            return;
        }
    }
    hconn_reply_json(c, 404, "{\"err\":\"not found\"}");
}

/* ---- lwIP callbacks */
static err_t h_on_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
    hconn_t *c = arg; (void)err;
    if (!c) { if (p) pbuf_free(p); else tcp_close(pcb); return ERR_OK; }
    if (!p) { c->fin = 1; return ERR_OK; }
    if (c->pend) pbuf_cat(c->pend, p); else c->pend = p;
    return ERR_OK;
}
static void h_on_err(void *arg, err_t err) { hconn_t *c = arg; (void)err; if (c) { c->pcb = 0; c->dead = 1; } }
static err_t h_on_accept(void *arg, struct tcp_pcb *pcb, err_t err) {
    (void)arg; (void)err;
    int slot = -1;
    for (int i = 0; i < HTTP_NCONN; i++) if (!hc[i].used) { slot = i; break; }
    /* If all slots are busy, evict the oldest idle keep-alive/speculative slot instead of aborting! */
    if (slot < 0) {
        u32 now = sys_now(), oldest = 0;
        for (int i = 0; i < HTTP_NCONN; i++) {
            if (hc[i].used && hc[i].st == ST_HDR && hc[i].hdr_n == 0) {
                u32 age = now - hc[i].last_ms;
                if (slot < 0 || age > oldest) { slot = i; oldest = age; }
            }
        }
        if (slot >= 0) hconn_drop(&hc[slot]);
    }
    if (slot < 0) { tcp_abort(pcb); return ERR_ABRT; }
    memset(&hc[slot], 0, sizeof hc[slot]);
    hc[slot].buf_idx = -1;
    hc[slot].used = 1; hc[slot].pcb = pcb; hc[slot].st = ST_HDR; hc[slot].last_ms = sys_now();
    tcp_arg(pcb, &hc[slot]); tcp_recv(pcb, h_on_recv); tcp_err(pcb, h_on_err);
    tcp_nagle_disable(pcb);
    return ERR_OK;
}

static int hconn_send_hdr(hconn_t *c) {
    if (c->rhdr_off >= c->rhdr_len) return 1;
    int room = hconn_room(c);
    if (room <= 0) return 0;
    int left = c->rhdr_len - c->rhdr_off;
    int k = left < room ? left : room;
    if (tcp_write(c->pcb, c->rhdr + c->rhdr_off, (u16_t)k, TCP_WRITE_FLAG_COPY) == ERR_OK) {
        c->rhdr_off += k; c->last_ms = sys_now();
        return c->rhdr_off >= c->rhdr_len;
    }
    return 0;
}

static void hconn_step(hconn_t *c) {
    if (c->dead) { hconn_drop(c); return; }
    u32 now = sys_now();
    u32 tmo = (c->st == ST_HDR && c->hdr_n == 0) ? (c->reqs ? HTTP_IDLE_MS : HTTP_SPEC_MS) : HTTP_XFER_MS;
    if (c->st != ST_CLOSING && now - c->last_ms > tmo) { hconn_drop(c); return; }

    if (c->st == ST_HDR) {
        int n = hconn_recv(c, c->hdr + c->hdr_n, HTTP_HDRMAX - 1 - c->hdr_n);
        if (n < 0) { hconn_drop(c); return; }
        if (n > 0) {
            c->hdr_n += n; c->hdr[c->hdr_n] = 0; c->last_ms = now;
            char *end = strstr(c->hdr, "\r\n\r\n");
            if (end) { handle_request(c, (int)(end - c->hdr + 4)); return; }
            if (c->hdr_n >= HTTP_HDRMAX - 1) { hconn_reply_json(c, 400, "{\"err\":\"header too large\"}"); return; }
        }
        return;
    }
    if (c->st == ST_UP_BODY) {
        for (int iter = 0; iter < 8; iter++) {
            u32 left = c->content_len - c->body_got;
            int want = left < sizeof c->xfer ? (int)left : (int)sizeof c->xfer;
            int n = hconn_recv(c, c->xfer, want);
            if (n < 0) { hconn_close_file(c); lfs_remove(&fs_lfs, c->path); hconn_drop(c); return; }
            if (n == 0) return;
            c->last_ms = now;
            if (lfs_file_write(&fs_lfs, &c->f, c->xfer, (lfs_size_t)n) != (lfs_ssize_t)n) {
                hconn_close_file(c); lfs_remove(&fs_lfs, c->path);
                hconn_reply_json(c, 500, "{\"ok\":false,\"err\":\"Flash pleine\"}");
                return;
            }
            c->body_got += (u32)n;
            if (c->body_got >= c->content_len) { finish_upload(c); return; }
        }
        return;
    }
    if (c->st == ST_SEND_MEM) {
        if (!hconn_send_hdr(c)) return;
        int wrote = (c->rhdr_off > 0);
        for (int iter = 0; iter < 6; iter++) {
            u32 left = c->mem_len - c->mem_off;
            if (!left) {
                if (c->pcb) tcp_output(c->pcb);
                hconn_finish_reply(c);
                return;
            }
            int room = hconn_room(c);
            if (room <= 0) break;
            u32 k = left < (u32)room ? left : (u32)room;
            if (k > 1400) k = 1400;
            if (tcp_write(c->pcb, c->mem_ptr + c->mem_off, (u16_t)k, TCP_WRITE_FLAG_COPY) != ERR_OK) break;
            c->mem_off += k; c->last_ms = now; wrote = 1;
            if (c->mem_off >= c->mem_len) {
                if (c->pcb) tcp_output(c->pcb);
                hconn_finish_reply(c);
                return;
            }
        }
        if (wrote && c->pcb) tcp_output(c->pcb);
        return;
    }
    if (c->st == ST_SEND_FILE) {
        if (!hconn_send_hdr(c)) return;
        int wrote = (c->rhdr_off > 0);
        for (int iter = 0; iter < 6; iter++) {
            int room = hconn_room(c);
            if (room <= 0) break;
            if (c->xfer_off >= c->xfer_n) {
                lfs_ssize_t r = lfs_file_read(&fs_lfs, &c->f, c->xfer, sizeof c->xfer);
                if (r <= 0) {
                    if (c->pcb) tcp_output(c->pcb);
                    hconn_finish_reply(c);
                    return;
                }
                c->xfer_n = (int)r; c->xfer_off = 0;
            }
            int left = c->xfer_n - c->xfer_off;
            int k = left < room ? left : room;
            if (tcp_write(c->pcb, c->xfer + c->xfer_off, (u16_t)k, TCP_WRITE_FLAG_COPY) != ERR_OK) break;
            c->xfer_off += k; c->last_ms = now; wrote = 1;
        }
        if (wrote && c->pcb) tcp_output(c->pcb);
        return;
    }
    if (c->st == ST_SEND_SHOT) {
        if (c->buf_idx < 0 || c->buf_idx >= HBUF_COUNT) { hconn_drop(c); return; }
        if (!hconn_send_hdr(c)) return;
        int wrote = (c->rhdr_off > 0);
        u8 *sbuf = (u8 *)hbuf_pool[c->buf_idx];
        for (int iter = 0; iter < 6; iter++) {
            int room = hconn_room(c);
            if (room <= 0) break;
            if (c->xfer_off >= c->xfer_n) {
                if (c->shot_y < 0) {
                    if (c->pcb) tcp_output(c->pcb);
                    hconn_finish_reply(c);
                    return;
                }
                const px_t *src = c->shot_fb + c->shot_y * GFX_W;
                u8 *dst = sbuf;
                for (int x = 0; x < GFX_W; x++) {
                    px_t p = src[x];
                    u8 r5 = (u8)((p >> 11) & 31);
                    u8 g6 = (u8)((p >> 5) & 63);
                    u8 b5 = (u8)(p & 31);
                    dst[x * 3 + 0] = (u8)((b5 << 3) | (b5 >> 2));
                    dst[x * 3 + 1] = (u8)((g6 << 2) | (g6 >> 4));
                    dst[x * 3 + 2] = (u8)((r5 << 3) | (r5 >> 2));
                }
                dst[GFX_W * 3 + 0] = 0;
                dst[GFX_W * 3 + 1] = 0;
                c->xfer_n = SHOT_ROW_BYTES;
                c->xfer_off = 0;
                c->shot_y--;
            }
            int left = c->xfer_n - c->xfer_off;
            int k = left < room ? left : room;
            if (k > 1400) k = 1400;
            if (tcp_write(c->pcb, sbuf + c->xfer_off, (u16_t)k, TCP_WRITE_FLAG_COPY) != ERR_OK) break;
            c->xfer_off += k; c->last_ms = now; wrote = 1;
        }
        if (wrote && c->pcb) tcp_output(c->pcb);
        return;
    }
    if (c->st == ST_CLOSING) {
        /* Drain any stray RX bytes and wait for final ACK before tcp_close (avoids premature TCP RST!) */
        u8 sink[128];
        while (hconn_recv(c, sink, sizeof sink) > 0) {}
        if (!c->pcb) { hconn_drop(c); return; }
        int drained = (tcp_sndbuf(c->pcb) >= TCP_SND_BUF);
        if (drained || c->fin || now - c->close_ms > HTTP_CLOSE_MS) {
            tcp_arg(c->pcb, 0); tcp_recv(c->pcb, 0); tcp_err(c->pcb, 0);
            if (tcp_close(c->pcb) == ERR_OK) {
                c->pcb = 0;
                hconn_drop(c);
            } else if (now - c->close_ms > HTTP_CLOSE_MS + 1500u) {
                hconn_drop(c);
            }
        }
        return;
    }
    hconn_drop(c);
}

static int httpd_open_(void) {
    if (hlistener) return 0;
    struct tcp_pcb *p = tcp_new();
    if (p) ip_set_option(p, SOF_REUSEADDR);
    if (!p || tcp_bind(p, IP4_ADDR_ANY, 80) != ERR_OK) { if (p) tcp_close(p); return -1; }
    hlistener = tcp_listen(p);
    if (!hlistener) { tcp_close(p); return -2; }
    tcp_accept(hlistener, h_on_accept);
    return 0;
}
static void httpd_close_(void) {
    for (int i = 0; i < HTTP_NCONN; i++) if (hc[i].used) hconn_drop(&hc[i]);
    memset(hbuf_used, 0, sizeof hbuf_used);
    if (hlistener) { tcp_arg(hlistener, 0); tcp_accept(hlistener, 0); tcp_close(hlistener); hlistener = 0; }
}
static void httpd_step_(void) {
    for (int i = 0; i < HTTP_NCONN; i++) if (hc[i].used) hconn_step(&hc[i]);
}

int httpd_open(void) { LOCK_TCPIP_CORE(); int r = httpd_open_(); UNLOCK_TCPIP_CORE(); return r; }
void httpd_close(void) { LOCK_TCPIP_CORE(); httpd_close_(); UNLOCK_TCPIP_CORE(); }
void httpd_step(void) { LOCK_TCPIP_CORE(); httpd_step_(); UNLOCK_TCPIP_CORE(); }
int httpd_busy(void) {
    for (int i = 0; i < HTTP_NCONN; i++)
        if (hc[i].used && (hc[i].st != ST_HDR || hc[i].hdr_n > 0)) return 1;
    return 0;
}
int httpd_apps_changed(void) { int r = h_apps_dirty; h_apps_dirty = 0; return r; }
