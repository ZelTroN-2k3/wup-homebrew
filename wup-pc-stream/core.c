/* wup_stream_core.dll — Native 60 FPS DXGI/x264/WASAPI/SendInput Streaming Engine for WUP PC Stream Pro.
 * Exports a clean C ABI for the .NET 8 WPF UI. GPL-3.0-or-later (links libwupstream / x264). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "wupstream.h"
#include "vigem_x360.h"

#define API __declspec(dllexport)

typedef struct {
    int running;
    int connected;
    int use_dxgi;
    float fps;
    int battery;
    int charging;
    uint32_t buttons;
    int lx, ly, rx, ry;
    int touched, tx, ty;
    int volume;
    int vigem_installed;
    int vigem_active;
    int vigem_slot;
    int vigem_rumble;
    char status[160];
} wup_core_status_t;

static CRITICAL_SECTION g_cs;
static int g_cs_init = 0;

static volatile int g_running = 0;
static volatile int g_stop_req = 0;
static volatile int g_connected = 0;
static volatile int g_use_dxgi = 0;
static volatile int g_profile = 0;
static volatile int g_quality = 1;
static volatile int g_opt_touch = 1;
static volatile int g_opt_audio = 1;
static volatile int g_opt_aspect = 1;
static volatile int g_opt_cursor = 1;
static volatile int g_rumble_ms = 0;
static volatile int g_backlight_req = -1;
static volatile HWND g_target_hwnd = NULL;

/* ViGEmBus Xbox 360 virtual controller state */
static vigem_x360_t g_vigem;
static volatile int g_vigem_installed = 0;
static volatile int g_vigem_rumble_lvl = 0;
static volatile int g_vigem_rumble_want = 0;
static DWORD g_vigem_last_try = 0;

static void on_vigem_rumble(uint8_t large_m, uint8_t small_m, uint8_t led) {
    (void)led;
    int lvl = large_m > small_m ? (int)large_m : (int)small_m;
    g_vigem_rumble_lvl = lvl;
    g_vigem_rumble_want = (lvl >= 24) ? 1 : 0;
}

static SHORT wup_axis_to_x360(int raw) {
    const int dz = 70;
    const double span = 1010.0;
    int a = raw < 0 ? -raw : raw;
    if (a <= dz) return 0;
    double norm = (double)(a - dz) / span;
    if (norm > 1.0) norm = 1.0;
    int v = (int)(norm * 32767.0);
    if (raw < 0) v = -v;
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    return (SHORT)v;
}

static char g_ip_cfg[64] = "";
static char g_status_txt[160] = "Pret - Appuyez sur [-] (Stream) dans le Homebrew Menu du GamePad.";
static float g_cur_fps = 0.0f;
static wupstream_input_t g_last_in;

static HANDLE g_stream_thread = NULL;
static wupstream *volatile g_pad = NULL;

static uint32_t *g_preview_buf = NULL;
static int g_preview_ready = 0;

/* Active capture -> GamePad display geometry */
static int g_cap_sx = 0, g_cap_sy = 0, g_cap_sw = 1920, g_cap_sh = 1080;
static int g_cap_dx = 0, g_cap_dy = 0, g_cap_dw = WUPSTREAM_W, g_cap_dh = WUPSTREAM_H;

static void ensure_cs(void) {
    if (!g_cs_init) {
        InitializeCriticalSection(&g_cs);
        g_cs_init = 1;
    }
}

static void set_status(const char *msg) {
    ensure_cs();
    EnterCriticalSection(&g_cs);
    snprintf(g_status_txt, sizeof g_status_txt, "%s", msg);
    LeaveCriticalSection(&g_cs);
}

/* ---- Input injection (Keyboard & Mouse via SendInput) ---- */
#define MAX_HELD_KEYS 16
static WORD g_held_vk[MAX_HELD_KEYS];
static int  g_held_cnt = 0;
static int  g_mouse_l_down = 0;
static int  g_mouse_r_down = 0;
static int  g_touch_l_down = 0;

static void send_key_vk(WORD vk, int down) {
    INPUT in;
    memset(&in, 0, sizeof in);
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.wScan = (WORD)MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
    DWORD fl = 0;
    if (vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT ||
        vk == VK_INSERT || vk == VK_DELETE || vk == VK_HOME || vk == VK_END ||
        vk == VK_PRIOR || vk == VK_NEXT)
        fl |= KEYEVENTF_EXTENDEDKEY;
    if (!down) fl |= KEYEVENTF_KEYUP;
    in.ki.dwFlags = fl;
    SendInput(1, &in, sizeof in);
}

static void sync_keys(const WORD *want, int want_cnt) {
    for (int i = 0; i < g_held_cnt; ) {
        int keep = 0;
        for (int j = 0; j < want_cnt; j++) {
            if (want[j] == g_held_vk[i]) { keep = 1; break; }
        }
        if (!keep) {
            send_key_vk(g_held_vk[i], 0);
            g_held_vk[i] = g_held_vk[--g_held_cnt];
        } else i++;
    }
    for (int j = 0; j < want_cnt; j++) {
        int already = 0;
        for (int i = 0; i < g_held_cnt; i++) {
            if (g_held_vk[i] == want[j]) { already = 1; break; }
        }
        if (!already && g_held_cnt < MAX_HELD_KEYS) {
            send_key_vk(want[j], 1);
            g_held_vk[g_held_cnt++] = want[j];
        }
    }
}

static void send_mouse_btn(int right, int down) {
    INPUT in;
    memset(&in, 0, sizeof in);
    in.type = INPUT_MOUSE;
    if (right) in.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
    else       in.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN  : MOUSEEVENTF_LEFTUP;
    SendInput(1, &in, sizeof in);
}

static void send_mouse_abs(int sx, int sy) {
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw < 2) vw = GetSystemMetrics(SM_CXSCREEN);
    if (vh < 2) vh = GetSystemMetrics(SM_CYSCREEN);
    if (vw < 2) vw = 1920;
    if (vh < 2) vh = 1080;

    LONG ax = (LONG)(((double)(sx - vx) * 65535.0) / (double)(vw - 1));
    LONG ay = (LONG)(((double)(sy - vy) * 65535.0) / (double)(vh - 1));
    if (ax < 0) ax = 0;
    if (ax > 65535) ax = 65535;
    if (ay < 0) ay = 0;
    if (ay > 65535) ay = 65535;

    INPUT in;
    memset(&in, 0, sizeof in);
    in.type = INPUT_MOUSE;
    in.mi.dx = ax;
    in.mi.dy = ay;
    in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    SendInput(1, &in, sizeof in);
}

static void send_mouse_rel(int dx, int dy) {
    if (dx == 0 && dy == 0) return;
    INPUT in;
    memset(&in, 0, sizeof in);
    in.type = INPUT_MOUSE;
    in.mi.dx = dx;
    in.mi.dy = dy;
    in.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &in, sizeof in);
}

static void input_release_all(void) {
    sync_keys(NULL, 0);
    if (g_mouse_l_down || g_touch_l_down) {
        send_mouse_btn(0, 0);
        g_mouse_l_down = 0;
        g_touch_l_down = 0;
    }
    if (g_mouse_r_down) {
        send_mouse_btn(1, 0);
        g_mouse_r_down = 0;
    }
}

static void add_want(WORD *arr, int *cnt, WORD vk) {
    if (!vk || *cnt >= MAX_HELD_KEYS) return;
    for (int i = 0; i < *cnt; i++) if (arr[i] == vk) return;
    arr[(*cnt)++] = vk;
}

static void process_gamepad_input(const wupstream_input_t *in) {
    int prof = g_profile;
    uint32_t b = in->buttons;

    if (g_opt_touch) {
        if (in->touched) {
            int dw = g_cap_dw > 0 ? g_cap_dw : WUPSTREAM_W;
            int dh = g_cap_dh > 0 ? g_cap_dh : WUPSTREAM_H;
            double u = (double)(in->tx - g_cap_dx) / (double)dw;
            double v = (double)(in->ty - g_cap_dy) / (double)dh;
            if (u < 0.0) u = 0.0;
            if (u > 1.0) u = 1.0;
            if (v < 0.0) v = 0.0;
            if (v > 1.0) v = 1.0;
            int sx = g_cap_sx + (int)(u * (double)(g_cap_sw - 1));
            int sy = g_cap_sy + (int)(v * (double)(g_cap_sh - 1));
            send_mouse_abs(sx, sy);
            if (!g_touch_l_down) {
                HWND tw = g_target_hwnd;
                if (tw && IsWindow(tw) && GetForegroundWindow() != tw)
                    SetForegroundWindow(tw);
                if (!g_mouse_l_down) send_mouse_btn(0, 1);
                g_touch_l_down = 1;
            }
        } else if (g_touch_l_down) {
            g_touch_l_down = 0;
            if (!g_mouse_l_down) send_mouse_btn(0, 0);
        }
    } else if (g_touch_l_down) {
        g_touch_l_down = 0;
        if (!g_mouse_l_down) send_mouse_btn(0, 0);
    }

    if (prof >= 4) {
        /* Xbox 360 Virtual Controller (ViGEmBus / XInput) */
        if (!g_vigem.active) {
            DWORD now = GetTickCount();
            if (now - g_vigem_last_try >= 2000u) {
                g_vigem_last_try = now;
                g_vigem_installed = vigem_is_installed();
                if (g_vigem_installed && vigem_x360_open(&g_vigem, on_vigem_rumble)) {
                    set_status("Manette Xbox 360 virtuelle connectee (ViGEmBus / XInput) !");
                }
            }
        }
        if (g_vigem.active) {
            XUSB_REPORT_T rep;
            memset(&rep, 0, sizeof rep);
            USHORT xb = 0;
            if (b & WUPSTREAM_UP)    xb |= XUSB_DPAD_UP;
            if (b & WUPSTREAM_DOWN)  xb |= XUSB_DPAD_DOWN;
            if (b & WUPSTREAM_LEFT)  xb |= XUSB_DPAD_LEFT;
            if (b & WUPSTREAM_RIGHT) xb |= XUSB_DPAD_RIGHT;
            if (b & WUPSTREAM_PLUS)  xb |= XUSB_START;
            if (b & WUPSTREAM_MINUS) xb |= XUSB_BACK;
            if (b & WUPSTREAM_L3)    xb |= XUSB_LEFT_THUMB;
            if (b & WUPSTREAM_R3)    xb |= XUSB_RIGHT_THUMB;
            if (b & WUPSTREAM_L)     xb |= XUSB_LEFT_SHOULDER;
            if (b & WUPSTREAM_R)     xb |= XUSB_RIGHT_SHOULDER;
            if (b & WUPSTREAM_TV)    xb |= XUSB_GUIDE;
            if (prof == 4) {
                /* Standard Xbox positional layout (bottom=A, right=B, left=X, top=Y) */
                if (b & WUPSTREAM_B) xb |= XUSB_A;
                if (b & WUPSTREAM_A) xb |= XUSB_B;
                if (b & WUPSTREAM_Y) xb |= XUSB_X;
                if (b & WUPSTREAM_X) xb |= XUSB_Y;
            } else {
                /* Direct Nintendo letter layout (A->A, B->B, X->X, Y->Y) */
                if (b & WUPSTREAM_A) xb |= XUSB_A;
                if (b & WUPSTREAM_B) xb |= XUSB_B;
                if (b & WUPSTREAM_X) xb |= XUSB_X;
                if (b & WUPSTREAM_Y) xb |= XUSB_Y;
            }
            rep.wButtons = xb;
            rep.bLeftTrigger  = (b & WUPSTREAM_ZL) ? 255 : 0;
            rep.bRightTrigger = (b & WUPSTREAM_ZR) ? 255 : 0;
            rep.sThumbLX = wup_axis_to_x360(in->lx);
            rep.sThumbLY = wup_axis_to_x360(in->ly);
            rep.sThumbRX = wup_axis_to_x360(in->rx);
            rep.sThumbRY = wup_axis_to_x360(in->ry);
            vigem_x360_submit(&g_vigem, &rep);
        }
        return;
    }

    int rx = in->rx, ry = in->ry;
    if (abs(rx) > 180 || abs(ry) > 180) {
        double nx = (abs(rx) > 180) ? ((double)(rx > 0 ? rx - 180 : rx + 180) / 920.0) : 0.0;
        double ny = (abs(ry) > 180) ? ((double)(ry > 0 ? ry - 180 : ry + 180) / 920.0) : 0.0;
        if (nx > 1.0) nx = 1.0;
        if (nx < -1.0) nx = -1.0;
        if (ny > 1.0) ny = 1.0;
        if (ny < -1.0) ny = -1.0;
        int mdx = (int)(nx * fabs(nx) * 18.0 + (nx > 0.05 ? 1.0 : (nx < -0.05 ? -1.0 : 0.0)));
        int mdy = (int)(-ny * fabs(ny) * 18.0 + (ny > 0.05 ? -1.0 : (ny < -0.05 ? 1.0 : 0.0)));
        send_mouse_rel(mdx, mdy);
    }

    int dir_u = (b & WUPSTREAM_UP)    || (in->ly > 380);
    int dir_d = (b & WUPSTREAM_DOWN)  || (in->ly < -380);
    int dir_l = (b & WUPSTREAM_LEFT)  || (in->lx < -380);
    int dir_r = (b & WUPSTREAM_RIGHT) || (in->lx > 380);

    WORD want[MAX_HELD_KEYS];
    int wcnt = 0;
    int want_ml = 0, want_mr = 0;

    if (prof == 0) {
        if (dir_u) add_want(want, &wcnt, VK_UP);
        if (dir_d) add_want(want, &wcnt, VK_DOWN);
        if (dir_l) add_want(want, &wcnt, VK_LEFT);
        if (dir_r) add_want(want, &wcnt, VK_RIGHT);
        if (b & WUPSTREAM_A)     add_want(want, &wcnt, VK_SPACE);
        if (b & WUPSTREAM_B)     add_want(want, &wcnt, VK_RETURN);
        if (b & WUPSTREAM_X)     add_want(want, &wcnt, VK_SHIFT);
        if (b & WUPSTREAM_Y)     add_want(want, &wcnt, VK_ESCAPE);
        if (b & WUPSTREAM_L)     add_want(want, &wcnt, VK_CONTROL);
        if (b & WUPSTREAM_R)     add_want(want, &wcnt, 'E');
        if (b & WUPSTREAM_PLUS)  add_want(want, &wcnt, VK_RETURN);
        if (b & WUPSTREAM_MINUS) add_want(want, &wcnt, VK_ESCAPE);
        if (b & WUPSTREAM_ZR)    want_ml = 1;
        if (b & WUPSTREAM_ZL)    want_mr = 1;
    } else if (prof == 1) {
        if (dir_u) add_want(want, &wcnt, 'Z');
        if (dir_d) add_want(want, &wcnt, 'S');
        if (dir_l) add_want(want, &wcnt, 'Q');
        if (dir_r) add_want(want, &wcnt, 'D');
        if (b & WUPSTREAM_A)     add_want(want, &wcnt, VK_SPACE);
        if (b & WUPSTREAM_B)     add_want(want, &wcnt, VK_SHIFT);
        if (b & WUPSTREAM_X)     add_want(want, &wcnt, 'E');
        if (b & WUPSTREAM_Y)     add_want(want, &wcnt, 'R');
        if (b & WUPSTREAM_L)     add_want(want, &wcnt, VK_CONTROL);
        if (b & WUPSTREAM_R)     add_want(want, &wcnt, VK_TAB);
        if (b & WUPSTREAM_PLUS)  add_want(want, &wcnt, VK_RETURN);
        if (b & WUPSTREAM_MINUS) add_want(want, &wcnt, VK_ESCAPE);
        if (b & WUPSTREAM_ZR)    want_ml = 1;
        if (b & WUPSTREAM_ZL)    want_mr = 1;
    } else if (prof == 2) {
        if (dir_u) add_want(want, &wcnt, 'W');
        if (dir_d) add_want(want, &wcnt, 'S');
        if (dir_l) add_want(want, &wcnt, 'A');
        if (dir_r) add_want(want, &wcnt, 'D');
        if (b & WUPSTREAM_A)     add_want(want, &wcnt, VK_SPACE);
        if (b & WUPSTREAM_B)     add_want(want, &wcnt, VK_SHIFT);
        if (b & WUPSTREAM_X)     add_want(want, &wcnt, 'E');
        if (b & WUPSTREAM_Y)     add_want(want, &wcnt, 'R');
        if (b & WUPSTREAM_L)     add_want(want, &wcnt, VK_CONTROL);
        if (b & WUPSTREAM_R)     add_want(want, &wcnt, VK_TAB);
        if (b & WUPSTREAM_PLUS)  add_want(want, &wcnt, VK_RETURN);
        if (b & WUPSTREAM_MINUS) add_want(want, &wcnt, VK_ESCAPE);
        if (b & WUPSTREAM_ZR)    want_ml = 1;
        if (b & WUPSTREAM_ZL)    want_mr = 1;
    } else {
        if (dir_u) add_want(want, &wcnt, VK_UP);
        if (dir_d) add_want(want, &wcnt, VK_DOWN);
        if (dir_l) add_want(want, &wcnt, VK_LEFT);
        if (dir_r) add_want(want, &wcnt, VK_RIGHT);
        if (b & (WUPSTREAM_A | WUPSTREAM_ZR)) want_ml = 1;
        if (b & WUPSTREAM_ZL)    want_mr = 1;
        if (b & WUPSTREAM_B)     add_want(want, &wcnt, VK_BACK);
        if (b & WUPSTREAM_X)     add_want(want, &wcnt, VK_SPACE);
        if (b & WUPSTREAM_Y)     add_want(want, &wcnt, VK_F5);
        if (b & WUPSTREAM_L)     add_want(want, &wcnt, VK_BROWSER_BACK);
        if (b & WUPSTREAM_R)     add_want(want, &wcnt, VK_BROWSER_FORWARD);
        if (b & WUPSTREAM_PLUS)  add_want(want, &wcnt, VK_RETURN);
        if (b & WUPSTREAM_MINUS) add_want(want, &wcnt, VK_ESCAPE);
    }

    sync_keys(want, wcnt);

    if (want_ml != g_mouse_l_down) {
        g_mouse_l_down = want_ml;
        if (!g_touch_l_down) send_mouse_btn(0, want_ml);
    }
    if (want_mr != g_mouse_r_down) {
        g_mouse_r_down = want_mr;
        send_mouse_btn(1, want_mr);
    }
}

/* ---- WASAPI Loopback Audio Capture Thread ---- */
static const CLSID CLSID_MMDevEnum = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
static const IID   IID_IMMDevEnum  = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
static const IID   IID_IAudClient  = {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
static const IID   IID_IAudCap     = {0xC8ADBD64, 0xE71E, 0x48A0, {0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17}};
static const GUID  SUBTYPE_FLOAT   = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

static DWORD WINAPI audio_thread_fn(LPVOID arg) {
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    IMMDeviceEnumerator *en = NULL;
    IMMDevice *dev = NULL;
    IAudioClient *cli = NULL;
    IAudioCaptureClient *cap = NULL;
    WAVEFORMATEX *wf = NULL;

    if (FAILED(CoCreateInstance(&CLSID_MMDevEnum, NULL, CLSCTX_ALL, &IID_IMMDevEnum, (void **)&en))) goto done;
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev))) goto done;
    if (FAILED(IMMDevice_Activate(dev, &IID_IAudClient, CLSCTX_ALL, NULL, (void **)&cli))) goto done;
    if (FAILED(IAudioClient_GetMixFormat(cli, &wf)) || !wf) goto done;
    if (FAILED(IAudioClient_Initialize(cli, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                       400000, 0, wf, NULL))) goto done;
    if (FAILED(IAudioClient_GetService(cli, &IID_IAudCap, (void **)&cap))) goto done;
    if (FAILED(IAudioClient_Start(cli))) goto done;

    int is_float = (wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
    if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf->cbSize >= 22) {
        WAVEFORMATEXTENSIBLE *wfe = (WAVEFORMATEXTENSIBLE *)wf;
        if (memcmp(&wfe->SubFormat, &SUBTYPE_FLOAT, sizeof(GUID)) == 0) is_float = 1;
    }
    int ch = wf->nChannels;
    int bps = wf->wBitsPerSample;
    double step = (double)wf->nSamplesPerSec / 48000.0;
    double pos = 0.0;
    static int16_t out_lr[4096 * 2];

    while (!g_stop_req && g_connected) {
        UINT32 pkt = 0;
        if (FAILED(IAudioCaptureClient_GetNextPacketSize(cap, &pkt))) break;
        if (pkt == 0) { Sleep(5); continue; }
        while (pkt > 0 && !g_stop_req && g_connected) {
            BYTE *data = NULL;
            UINT32 nframes = 0;
            DWORD flags = 0;
            if (FAILED(IAudioCaptureClient_GetBuffer(cap, &data, &nframes, &flags, NULL, NULL))) break;

            wupstream *pad = g_pad;
            if (pad && g_opt_audio && nframes > 0 && !(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                int out_n = 0;
                while (pos < (double)nframes && out_n < 4096) {
                    UINT32 idx = (UINT32)pos;
                    float fl = 0.0f, fr = 0.0f;
                    if (is_float && bps == 32) {
                        const float *fp = (const float *)data + idx * (UINT32)ch;
                        fl = fp[0];
                        fr = (ch >= 2) ? fp[1] : fp[0];
                    } else if (bps == 16) {
                        const int16_t *sp = (const int16_t *)data + idx * (UINT32)ch;
                        fl = (float)sp[0] / 32768.0f;
                        fr = (ch >= 2) ? ((float)sp[1] / 32768.0f) : fl;
                    }
                    int il = (int)(fl * 32767.0f);
                    int ir = (int)(fr * 32767.0f);
                    if (il > 32767) il = 32767;
                    if (il < -32768) il = -32768;
                    if (ir > 32767) ir = 32767;
                    if (ir < -32768) ir = -32768;
                    out_lr[out_n * 2]     = (int16_t)il;
                    out_lr[out_n * 2 + 1] = (int16_t)ir;
                    out_n++;
                    pos += step;
                }
                pos -= (double)nframes;
                if (pos < 0.0) pos = 0.0;
                if (out_n > 0) wupstream_audio(pad, out_lr, out_n);
            } else {
                pos = 0.0;
            }
            IAudioCaptureClient_ReleaseBuffer(cap, nframes);
            if (FAILED(IAudioCaptureClient_GetNextPacketSize(cap, &pkt))) break;
        }
    }
    IAudioClient_Stop(cli);
done:
    if (wf)  CoTaskMemFree(wf);
    if (cap) IAudioCaptureClient_Release(cap);
    if (cli) IAudioClient_Release(cli);
    if (dev) IMMDevice_Release(dev);
    if (en)  IMMDeviceEnumerator_Release(en);
    CoUninitialize();
    return 0;
}

/* ---- DXGI Desktop Duplication (D3D11) ---- */
typedef struct {
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    IDXGIOutputDuplication *dupl;
    ID3D11Texture2D *staging;
    int desk_x, desk_y, desk_w, desk_h;
    int ready;
} dxgi_cap_t;

static void dxgi_close(dxgi_cap_t *c) {
    if (c->staging) { ID3D11Texture2D_Release(c->staging); c->staging = NULL; }
    if (c->dupl)    { IDXGIOutputDuplication_Release(c->dupl); c->dupl = NULL; }
    if (c->ctx)     { ID3D11DeviceContext_Release(c->ctx); c->ctx = NULL; }
    if (c->dev)     { ID3D11Device_Release(c->dev); c->dev = NULL; }
    c->ready = 0;
}

static int dxgi_init(dxgi_cap_t *c) {
    memset(c, 0, sizeof *c);
    IDXGIDevice *ddev = NULL;
    IDXGIAdapter *adap = NULL;
    IDXGIOutput *out = NULL;
    IDXGIOutput1 *out1 = NULL;

    D3D_FEATURE_LEVEL fl;
    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0,
                                 D3D11_SDK_VERSION, &c->dev, &fl, &c->ctx))) goto fail;
    if (FAILED(ID3D11Device_QueryInterface(c->dev, &IID_IDXGIDevice, (void **)&ddev))) goto fail;
    if (FAILED(IDXGIDevice_GetAdapter(ddev, &adap))) goto fail;
    if (FAILED(IDXGIAdapter_EnumOutputs(adap, 0, &out))) goto fail;

    DXGI_OUTPUT_DESC od;
    IDXGIOutput_GetDesc(out, &od);
    c->desk_x = od.DesktopCoordinates.left;
    c->desk_y = od.DesktopCoordinates.top;
    c->desk_w = od.DesktopCoordinates.right - od.DesktopCoordinates.left;
    c->desk_h = od.DesktopCoordinates.bottom - od.DesktopCoordinates.top;

    if (FAILED(IDXGIOutput_QueryInterface(out, &IID_IDXGIOutput1, (void **)&out1))) goto fail;
    if (FAILED(IDXGIOutput1_DuplicateOutput(out1, (IUnknown *)c->dev, &c->dupl))) goto fail;

    D3D11_TEXTURE2D_DESC td;
    memset(&td, 0, sizeof td);
    td.Width = (UINT)c->desk_w;
    td.Height = (UINT)c->desk_h;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_STAGING;
    td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(ID3D11Device_CreateTexture2D(c->dev, &td, NULL, &c->staging))) goto fail;

    IDXGIOutput1_Release(out1);
    IDXGIOutput_Release(out);
    IDXGIAdapter_Release(adap);
    IDXGIDevice_Release(ddev);
    c->ready = 1;
    return 1;

fail:
    if (out1) IDXGIOutput1_Release(out1);
    if (out)  IDXGIOutput_Release(out);
    if (adap) IDXGIAdapter_Release(adap);
    if (ddev) IDXGIDevice_Release(ddev);
    dxgi_close(c);
    return 0;
}

static void fast_scale_bgra(const uint8_t *src, int src_pitch, int desk_w, int desk_h,
                            int sx, int sy, int sw, int sh,
                            uint32_t *dst, int dx, int dy, int dw, int dh) {
    if (dx > 0 || dy > 0 || dw < WUPSTREAM_W || dh < WUPSTREAM_H)
        memset(dst, 0, WUPSTREAM_W * WUPSTREAM_H * 4);
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;

    static int xlut[WUPSTREAM_W];
    int avg2 = (sw >= dw * 2 - 64);
    for (int x = 0; x < dw; x++) {
        int px = sx + (x * sw) / dw;
        if (px < 0) px = 0;
        if (px >= desk_w) px = desk_w - 1;
        xlut[x] = px;
    }

    for (int y = 0; y < dh; y++) {
        int py = sy + (y * sh) / dh;
        if (py < 0) py = 0;
        if (py >= desk_h) py = desk_h - 1;
        const uint32_t *srow = (const uint32_t *)(src + (size_t)py * (size_t)src_pitch);
        uint32_t *drow = dst + (dy + y) * WUPSTREAM_W + dx;
        if (avg2) {
            int maxx = desk_w - 1;
            for (int x = 0; x < dw; x++) {
                int rx = xlut[x];
                uint32_t a = srow[rx];
                uint32_t b = srow[rx < maxx ? rx + 1 : rx];
                drow[x] = ((a & 0xFEFEFEFEu) >> 1) + ((b & 0xFEFEFEFEu) >> 1) + (a & b & 0x01010101u);
            }
        } else {
            for (int x = 0; x < dw; x++) drow[x] = srow[xlut[x]];
        }
    }
}

static void draw_soft_cursor(uint32_t *dst) {
    if (!g_opt_cursor) return;
    CURSORINFO ci;
    memset(&ci, 0, sizeof ci);
    ci.cbSize = sizeof ci;
    if (!GetCursorInfo(&ci) || !(ci.flags & CURSOR_SHOWING)) return;

    int cx = ci.ptScreenPos.x - g_cap_sx;
    int cy = ci.ptScreenPos.y - g_cap_sy;
    if (cx < 0 || cy < 0 || cx >= g_cap_sw || cy >= g_cap_sh) return;

    int gx = g_cap_dx + (cx * g_cap_dw) / (g_cap_sw > 0 ? g_cap_sw : 1);
    int gy = g_cap_dy + (cy * g_cap_dh) / (g_cap_sh > 0 ? g_cap_sh : 1);

    static const char *ARROW[14] = {
        "B", "BB", "BWB", "BWWB", "BWWWB", "BWWWWB", "BWWWWWB",
        "BWWWWWWB", "BWWWWWWWB", "BWWWWBBBBB", "BWWBWB", "BWB BWB", "BB   BWB", "      BB"
    };
    for (int r = 0; r < 14; r++) {
        int py = gy + r;
        if (py < 0 || py >= WUPSTREAM_H) continue;
        for (int c = 0; ARROW[r][c]; c++) {
            int px = gx + c;
            if (px < 0 || px >= WUPSTREAM_W) continue;
            if (ARROW[r][c] == 'B') dst[py * WUPSTREAM_W + px] = 0xFF000000u;
            else if (ARROW[r][c] == 'W') dst[py * WUPSTREAM_W + px] = 0xFFFFFFFFu;
        }
    }
}

/* ---- Main Streaming Thread ---- */
static DWORD WINAPI stream_thread_fn(LPVOID arg) {
    (void)arg;

    static const char *Q_KBPS[3] = { "3500", "5500", "8500" };
    static const char *Q_CRF[3]  = { "25",   "22",   "19"   };
    static const char *Q_X264[3] = { "subme=1:me=dia:trellis=0:aq-mode=0", "subme=2:trellis=0", "subme=3" };
    int qi = g_quality;
    if (qi < 0 || qi > 2) qi = 1;
    _putenv_s("WUPSTREAM_KBPS", Q_KBPS[qi]);
    _putenv_s("WUPSTREAM_CRF",  Q_CRF[qi]);
    _putenv_s("WUPSTREAM_X264", Q_X264[qi]);

    const char *ip_arg = g_ip_cfg[0] ? g_ip_cfg : NULL;
    char msg[160];
    if (ip_arg) snprintf(msg, sizeof msg, "Connexion au GamePad (%s)... Ouvrez Stream [-]", ip_arg);
    else snprintf(msg, sizeof msg, "Recherche du GamePad sur le Wi-Fi... Ouvrez Stream [-]");
    set_status(msg);

    wupstream *pad = wupstream_open(ip_arg, 30000, "WUP PC Stream");
    if (!pad) {
        set_status("Aucun GamePad trouve (timeout 30 s). Ouvrez Stream [-] sur le GamePad.");
        g_running = 0;
        return 0;
    }

    g_pad = pad;
    g_connected = 1;
    wupstream_offer_quit(pad, 1);

    HANDLE aud_th = CreateThread(NULL, 0, audio_thread_fn, NULL, 0, NULL);

    dxgi_cap_t dxgi;
    int use_dxgi = dxgi_init(&dxgi);
    g_use_dxgi = use_dxgi;

    uint32_t *base_px = (uint32_t *)calloc(WUPSTREAM_W * WUPSTREAM_H, 4);
    uint32_t *send_px = (uint32_t *)calloc(WUPSTREAM_W * WUPSTREAM_H, 4);

    HDC scr_dc = GetDC(NULL);
    HDC gdi_dc = NULL;
    HBITMAP gdi_bmp = NULL;
    HGDIOBJ old_gdi = NULL;
    void *gdi_px = NULL;
    if (!use_dxgi) {
        BITMAPINFO bi;
        memset(&bi, 0, sizeof bi);
        bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth       = WUPSTREAM_W;
        bi.bmiHeader.biHeight      = -WUPSTREAM_H;
        bi.bmiHeader.biPlanes      = 1;
        bi.bmiHeader.biBitCount    = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        gdi_dc = CreateCompatibleDC(scr_dc);
        gdi_bmp = CreateDIBSection(scr_dc, &bi, DIB_RGB_COLORS, &gdi_px, NULL, 0);
        old_gdi = SelectObject(gdi_dc, gdi_bmp);
    }

    DWORD t_fps = GetTickCount(), last_prev = 0;
    int frames = 0;
    DWORD rumble_off_at = 0;
    int vigem_rumble_hw = 0;
    int last_prof = g_profile;
    int have_first = 0;
    g_vigem_last_try = 0;
    g_vigem_rumble_lvl = 0;
    g_vigem_rumble_want = 0;

    set_status(use_dxgi ? "Connecte ! Capture GPU DXGI 60 FPS active." : "Connecte ! Capture GDI rapide active.");

    while (!g_stop_req) {
        wupstream_input_t in;
        if (wupstream_input(pad, &in) != 0) { set_status("GamePad deconnecte."); break; }
        if (wupstream_quit_asked(pad))      { set_status("Arret demande depuis le GamePad (HOME)."); break; }

        EnterCriticalSection(&g_cs);
        g_last_in = in;
        LeaveCriticalSection(&g_cs);

        if (g_profile != last_prof) {
            input_release_all();
            if (g_profile < 4 && g_vigem.active) {
                vigem_x360_close(&g_vigem);
                g_vigem_rumble_lvl = 0;
                g_vigem_rumble_want = 0;
                if (vigem_rumble_hw) { wupstream_rumble(pad, 0); vigem_rumble_hw = 0; }
            }
            g_vigem_last_try = 0;
            last_prof = g_profile;
        }

        int rms = g_rumble_ms;
        if (rms > 0) {
            g_rumble_ms = 0;
            wupstream_rumble(pad, 1);
            rumble_off_at = GetTickCount() + (DWORD)rms;
        }
        if (rumble_off_at && GetTickCount() >= rumble_off_at) {
            wupstream_rumble(pad, vigem_rumble_hw ? 1 : 0);
            rumble_off_at = 0;
        }
        if (!rumble_off_at && g_vigem_rumble_want != vigem_rumble_hw) {
            vigem_rumble_hw = g_vigem_rumble_want;
            wupstream_rumble(pad, vigem_rumble_hw);
        }

        int bl = g_backlight_req;
        if (bl >= 0) {
            g_backlight_req = -1;
            wupstream_backlight(pad, bl, 0);
        }

        process_gamepad_input(&in);

        int desk_x = use_dxgi ? dxgi.desk_x : 0;
        int desk_y = use_dxgi ? dxgi.desk_y : 0;
        int desk_w = use_dxgi ? dxgi.desk_w : GetSystemMetrics(SM_CXSCREEN);
        int desk_h = use_dxgi ? dxgi.desk_h : GetSystemMetrics(SM_CYSCREEN);
        int sx = desk_x, sy = desk_y, sw = desk_w, sh = desk_h;

        HWND tw = g_target_hwnd;
        if (tw && IsWindow(tw) && !IsIconic(tw)) {
            RECT cr;
            if (GetClientRect(tw, &cr)) {
                int cw = cr.right - cr.left, ch = cr.bottom - cr.top;
                if (cw >= 32 && ch >= 32) {
                    POINT pt = { 0, 0 };
                    ClientToScreen(tw, &pt);
                    int rx0 = pt.x, ry0 = pt.y, rx1 = pt.x + cw, ry1 = pt.y + ch;
                    if (rx0 < desk_x) rx0 = desk_x;
                    if (ry0 < desk_y) ry0 = desk_y;
                    if (rx1 > desk_x + desk_w) rx1 = desk_x + desk_w;
                    if (ry1 > desk_y + desk_h) ry1 = desk_y + desk_h;
                    if (rx1 - rx0 >= 32 && ry1 - ry0 >= 32) {
                        sx = rx0; sy = ry0; sw = rx1 - rx0; sh = ry1 - ry0;
                    }
                }
            }
        }
        if (sw < 16) sw = 854;
        if (sh < 16) sh = 480;

        int dx = 0, dy = 0, dw = WUPSTREAM_W, dh = WUPSTREAM_H;
        if (g_opt_aspect) {
            double sa = (double)sw / (double)sh;
            double da = (double)WUPSTREAM_W / (double)WUPSTREAM_H;
            if (sa > da) {
                dw = WUPSTREAM_W;
                dh = (int)((double)WUPSTREAM_W / sa + 0.5);
                if (dh > WUPSTREAM_H) dh = WUPSTREAM_H;
                dy = (WUPSTREAM_H - dh) / 2;
            } else {
                dh = WUPSTREAM_H;
                dw = (int)((double)WUPSTREAM_H * sa + 0.5);
                if (dw > WUPSTREAM_W) dw = WUPSTREAM_W;
                dx = (WUPSTREAM_W - dw) / 2;
            }
        }

        g_cap_sx = sx; g_cap_sy = sy; g_cap_sw = sw; g_cap_sh = sh;
        g_cap_dx = dx; g_cap_dy = dy; g_cap_dw = dw; g_cap_dh = dh;

        if (use_dxgi && dxgi.ready) {
            DXGI_OUTDUPL_FRAME_INFO fi;
            IDXGIResource *res = NULL;
            HRESULT hr = IDXGIOutputDuplication_AcquireNextFrame(dxgi.dupl, have_first ? 0 : 16, &fi, &res);
            if (SUCCEEDED(hr) && res) {
                ID3D11Texture2D *tex = NULL;
                if (SUCCEEDED(IDXGIResource_QueryInterface(res, &IID_ID3D11Texture2D, (void **)&tex)) && tex) {
                    ID3D11DeviceContext_CopyResource(dxgi.ctx, (ID3D11Resource *)dxgi.staging, (ID3D11Resource *)tex);
                    ID3D11Texture2D_Release(tex);
                }
                IDXGIResource_Release(res);
                IDXGIOutputDuplication_ReleaseFrame(dxgi.dupl);

                D3D11_MAPPED_SUBRESOURCE map;
                if (SUCCEEDED(ID3D11DeviceContext_Map(dxgi.ctx, (ID3D11Resource *)dxgi.staging, 0, D3D11_MAP_READ, 0, &map))) {
                    fast_scale_bgra((const uint8_t *)map.pData, (int)map.RowPitch,
                                    dxgi.desk_w, dxgi.desk_h,
                                    sx - dxgi.desk_x, sy - dxgi.desk_y, sw, sh,
                                    base_px, dx, dy, dw, dh);
                    ID3D11DeviceContext_Unmap(dxgi.ctx, (ID3D11Resource *)dxgi.staging, 0);
                    have_first = 1;
                }
            } else if (hr == DXGI_ERROR_ACCESS_LOST) {
                dxgi_close(&dxgi);
                use_dxgi = dxgi_init(&dxgi);
                g_use_dxgi = use_dxgi;
            }
        } else {
            if (dw < WUPSTREAM_W || dh < WUPSTREAM_H) memset(gdi_px, 0, WUPSTREAM_W * WUPSTREAM_H * 4);
            SetStretchBltMode(gdi_dc, COLORONCOLOR);
            StretchBlt(gdi_dc, dx, dy, dw, dh, scr_dc, sx, sy, sw, sh, SRCCOPY);
            memcpy(base_px, gdi_px, WUPSTREAM_W * WUPSTREAM_H * 4);
            have_first = 1;
        }

        memcpy(send_px, base_px, WUPSTREAM_W * WUPSTREAM_H * 4);
        draw_soft_cursor(send_px);

        /* Snapshot preview at ~15 FPS for WPF UI (zero impact on 60 FPS stream) */
        DWORD now = GetTickCount();
        if (now - last_prev >= 66) {
            last_prev = now;
            EnterCriticalSection(&g_cs);
            if (!g_preview_buf) g_preview_buf = (uint32_t *)malloc(WUPSTREAM_W * WUPSTREAM_H * 4);
            if (g_preview_buf) {
                memcpy(g_preview_buf, send_px, WUPSTREAM_W * WUPSTREAM_H * 4);
                g_preview_ready = 1;
            }
            LeaveCriticalSection(&g_cs);
        }

        if (wupstream_frame(pad, send_px, WUPSTREAM_W * 4, WUPSTREAM_BGRA) != 0) {
            set_status("Connexion perdue avec le GamePad.");
            break;
        }

        frames++;
        if (now - t_fps >= 1000) {
            g_cur_fps = (float)((double)frames * 1000.0 / (double)(now - t_fps));
            frames = 0;
            t_fps = now;
            snprintf(msg, sizeof msg, "Streaming actif (%s) - %.1f FPS",
                     use_dxgi ? "DXGI GPU" : "GDI", g_cur_fps);
            set_status(msg);
        }
    }

    input_release_all();
    vigem_x360_close(&g_vigem);
    g_vigem_rumble_lvl = 0;
    g_vigem_rumble_want = 0;
    g_connected = 0;
    g_cur_fps = 0.0f;
    g_pad = NULL;
    if (aud_th) { WaitForSingleObject(aud_th, 1000); CloseHandle(aud_th); }
    wupstream_rumble(pad, 0);
    wupstream_close(pad);

    dxgi_close(&dxgi);
    if (gdi_bmp) { SelectObject(gdi_dc, old_gdi); DeleteObject(gdi_bmp); }
    if (gdi_dc)  DeleteDC(gdi_dc);
    ReleaseDC(NULL, scr_dc);
    free(base_px);
    free(send_px);

    g_running = 0;
    return 0;
}

/* ---- Exported C API ---- */
API int wup_core_start(const char *ip, int quality) {
    ensure_cs();
    if (g_running) return 0;
    if (g_stream_thread) { CloseHandle(g_stream_thread); g_stream_thread = NULL; }
    snprintf(g_ip_cfg, sizeof g_ip_cfg, "%s", ip ? ip : "");
    g_quality = (quality >= 0 && quality <= 2) ? quality : 1;
    g_stop_req = 0;
    g_running = 1;
    g_preview_ready = 0;
    g_stream_thread = CreateThread(NULL, 0, stream_thread_fn, NULL, 0, NULL);
    return g_stream_thread ? 1 : 0;
}

API void wup_core_stop(void) {
    ensure_cs();
    if (!g_running && !g_stream_thread) return;
    g_stop_req = 1;
    set_status("Arret du stream...");
    if (g_stream_thread) {
        WaitForSingleObject(g_stream_thread, 4000);
        CloseHandle(g_stream_thread);
        g_stream_thread = NULL;
    }
    g_running = 0;
    g_connected = 0;
    g_cur_fps = 0.0f;
    set_status("Arrete - Pret a reconnecter.");
}

API void wup_core_set_target(intptr_t hwnd) {
    g_target_hwnd = (HWND)hwnd;
}

API void wup_core_set_profile(int profile) {
    if (profile >= 0 && profile <= 5) g_profile = profile;
}

API int wup_core_refresh_vigem(void) {
    g_vigem_installed = vigem_is_installed();
    g_vigem_last_try = 0;
    return g_vigem_installed;
}

API void wup_core_set_options(int touch, int audio, int aspect, int cursor) {
    g_opt_touch  = touch  ? 1 : 0;
    g_opt_audio  = audio  ? 1 : 0;
    g_opt_aspect = aspect ? 1 : 0;
    g_opt_cursor = cursor ? 1 : 0;
}

API void wup_core_rumble(int ms) {
    g_rumble_ms = ms > 0 ? ms : 260;
}

API void wup_core_backlight(int level) {
    if (level >= 0 && level <= 6) g_backlight_req = level;
}

API void wup_core_get_status(wup_core_status_t *out) {
    if (!out) return;
    ensure_cs();
    EnterCriticalSection(&g_cs);
    out->running   = g_running;
    out->connected = g_connected;
    out->use_dxgi  = g_use_dxgi;
    out->fps       = g_cur_fps;
    out->battery   = g_connected ? g_last_in.battery : -1;
    out->charging  = g_connected ? g_last_in.charging : 0;
    out->buttons   = g_connected ? g_last_in.buttons : 0;
    out->lx        = g_connected ? g_last_in.lx : 0;
    out->ly        = g_connected ? g_last_in.ly : 0;
    out->rx        = g_connected ? g_last_in.rx : 0;
    out->ry        = g_connected ? g_last_in.ry : 0;
    out->touched   = g_connected ? g_last_in.touched : 0;
    out->tx        = g_connected ? g_last_in.tx : 0;
    out->ty        = g_connected ? g_last_in.ty : 0;
    out->volume          = g_connected ? g_last_in.volume : 0;
    out->vigem_installed = g_vigem_installed;
    out->vigem_active    = g_vigem.active;
    out->vigem_slot      = g_vigem.active ? g_vigem.user_index : -1;
    out->vigem_rumble    = g_vigem.active ? g_vigem_rumble_lvl : 0;
    snprintf(out->status, sizeof out->status, "%s", g_status_txt);
    LeaveCriticalSection(&g_cs);
}

API int wup_core_copy_preview(uint8_t *dst_bgra, int dst_bytes) {
    if (!dst_bgra || dst_bytes < WUPSTREAM_W * WUPSTREAM_H * 4) return 0;
    ensure_cs();
    int ok = 0;
    EnterCriticalSection(&g_cs);
    if (g_preview_ready && g_preview_buf) {
        memcpy(dst_bgra, g_preview_buf, WUPSTREAM_W * WUPSTREAM_H * 4);
        ok = 1;
    }
    LeaveCriticalSection(&g_cs);
    return ok;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)hinst; (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        ensure_cs();
        memset(&g_vigem, 0, sizeof g_vigem);
        g_vigem.bus = INVALID_HANDLE_VALUE;
        g_vigem.user_index = -1;
        g_vigem_installed = vigem_is_installed();
    } else if (reason == DLL_PROCESS_DETACH) {
        vigem_x360_close(&g_vigem);
        if (g_preview_buf) { free(g_preview_buf); g_preview_buf = NULL; }
    }
    return TRUE;
}
