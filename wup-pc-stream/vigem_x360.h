/* vigem_x360.h — Zero-dependency native Windows ViGEmBus Xbox 360 virtual controller client.
 * Communicates directly with Nefarius ViGEmBus.sys via SetupAPI + DeviceIoControl (MIT-compatible ABI).
 * Supports full XInput analog sticks, triggers, buttons, Guide button, Player LED index & Rumble feedback. */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <setupapi.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>

/* {96E42B22-F5E9-42F8-B043-ED0F932F014F} */
static const GUID VIGEM_BUS_GUID = {
    0x96E42B22u, 0xF5E9u, 0x42F8u,
    { 0xB0, 0x43, 0xED, 0x0F, 0x93, 0x2F, 0x01, 0x4F }
};

#define VIGEM_COMMON_VERSION 0x0001u
#ifndef FILE_DEVICE_BUS_EXTENDER
#define FILE_DEVICE_BUS_EXTENDER 0x0000002Au
#endif

#define VIGEM_W_IOCTL(idx)  CTL_CODE(FILE_DEVICE_BUS_EXTENDER, (idx), METHOD_BUFFERED, FILE_WRITE_DATA)
#define VIGEM_RW_IOCTL(idx) CTL_CODE(FILE_DEVICE_BUS_EXTENDER, (idx), METHOD_BUFFERED, FILE_WRITE_DATA | FILE_READ_DATA)

#define IOCTL_VIGEM_BASE                0x801u
#define IOCTL_VIGEM_PLUGIN_TARGET       VIGEM_W_IOCTL(IOCTL_VIGEM_BASE + 0x000u)
#define IOCTL_VIGEM_UNPLUG_TARGET       VIGEM_W_IOCTL(IOCTL_VIGEM_BASE + 0x001u)
#define IOCTL_VIGEM_CHECK_VERSION       VIGEM_W_IOCTL(IOCTL_VIGEM_BASE + 0x002u)
#define IOCTL_VIGEM_WAIT_DEVICE_READY   VIGEM_W_IOCTL(IOCTL_VIGEM_BASE + 0x003u)
#define IOCTL_XUSB_REQUEST_NOTIFICATION VIGEM_RW_IOCTL(IOCTL_VIGEM_BASE + 0x200u)
#define IOCTL_XUSB_SUBMIT_REPORT        VIGEM_W_IOCTL(IOCTL_VIGEM_BASE + 0x201u)
#define IOCTL_XUSB_GET_USER_INDEX       VIGEM_RW_IOCTL(IOCTL_VIGEM_BASE + 0x206u)

/* Xbox 360 XUSB button masks */
#define XUSB_DPAD_UP        0x0001u
#define XUSB_DPAD_DOWN      0x0002u
#define XUSB_DPAD_LEFT      0x0004u
#define XUSB_DPAD_RIGHT     0x0008u
#define XUSB_START          0x0010u
#define XUSB_BACK           0x0020u
#define XUSB_LEFT_THUMB     0x0040u
#define XUSB_RIGHT_THUMB    0x0080u
#define XUSB_LEFT_SHOULDER  0x0100u
#define XUSB_RIGHT_SHOULDER 0x0200u
#define XUSB_GUIDE          0x0400u
#define XUSB_A              0x1000u
#define XUSB_B              0x2000u
#define XUSB_X              0x4000u
#define XUSB_Y              0x8000u

typedef struct {
    ULONG Size;
    ULONG Version;
} VIGEM_CHECK_VERSION_T;

typedef struct {
    ULONG  Size;
    ULONG  SerialNo;
    ULONG  TargetType; /* 0 = Xbox360Wired */
    USHORT VendorId;
    USHORT ProductId;
} VIGEM_PLUGIN_TARGET_T;

typedef struct {
    ULONG Size;
    ULONG SerialNo;
} VIGEM_UNPLUG_TARGET_T;

typedef struct {
    ULONG Size;
    ULONG SerialNo;
} VIGEM_WAIT_READY_T;

typedef struct {
    USHORT wButtons;
    BYTE   bLeftTrigger;
    BYTE   bRightTrigger;
    SHORT  sThumbLX;
    SHORT  sThumbLY;
    SHORT  sThumbRX;
    SHORT  sThumbRY;
} XUSB_REPORT_T;

typedef struct {
    ULONG         Size;
    ULONG         SerialNo;
    XUSB_REPORT_T Report;
} XUSB_SUBMIT_REPORT_T;

typedef struct {
    ULONG Size;
    ULONG SerialNo;
    UCHAR LargeMotor;
    UCHAR SmallMotor;
    UCHAR LedNumber;
} XUSB_REQUEST_NOTIFICATION_T;

typedef struct {
    ULONG Size;
    ULONG SerialNo;
    ULONG UserIndex;
} XUSB_GET_USER_INDEX_T;

typedef void (*vigem_rumble_cb_t)(uint8_t large_motor, uint8_t small_motor, uint8_t led_index);

typedef struct {
    HANDLE            bus;
    ULONG             serial;
    int               user_index; /* 0..3 or -1 */
    int               active;
    volatile int      stop_notify;
    HANDLE            notify_thread;
    vigem_rumble_cb_t rumble_cb;
    uint8_t           last_large;
    uint8_t           last_small;
} vigem_x360_t;

static int vigem_find_bus_path(char *out_path, size_t out_sz) {
    HDEVINFO info = SetupDiGetClassDevsA(&VIGEM_BUS_GUID, NULL, NULL,
                                         DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (info == INVALID_HANDLE_VALUE) return 0;

    SP_DEVICE_INTERFACE_DATA ifdata;
    memset(&ifdata, 0, sizeof ifdata);
    ifdata.cbSize = sizeof ifdata;

    int found = 0;
    if (SetupDiEnumDeviceInterfaces(info, NULL, &VIGEM_BUS_GUID, 0, &ifdata)) {
        DWORD req = 0;
        SetupDiGetDeviceInterfaceDetailA(info, &ifdata, NULL, 0, &req, NULL);
        if (req > 0 && req < 2048) {
            BYTE buf[2048];
            PSP_DEVICE_INTERFACE_DETAIL_DATA_A det = (PSP_DEVICE_INTERFACE_DETAIL_DATA_A)buf;
            memset(det, 0, req);
            det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);
            if (SetupDiGetDeviceInterfaceDetailA(info, &ifdata, det, req, NULL, NULL)) {
                if (out_path && out_sz > 0)
                    snprintf(out_path, out_sz, "%s", det->DevicePath);
                found = 1;
            }
        }
    }
    SetupDiDestroyDeviceInfoList(info);
    return found;
}

static int vigem_is_installed(void) {
    return vigem_find_bus_path(NULL, 0);
}

static int vigem_ioctl_sync(HANDLE h, DWORD code, void *in_buf, DWORD in_sz, void *out_buf, DWORD out_sz, DWORD timeout_ms) {
    OVERLAPPED ov;
    memset(&ov, 0, sizeof ov);
    ov.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!ov.hEvent) return 0;

    DWORD bytes = 0;
    BOOL ok = DeviceIoControl(h, code, in_buf, in_sz, out_buf, out_sz, &bytes, &ov);
    if (!ok) {
        if (GetLastError() == ERROR_IO_PENDING) {
            DWORD w = WaitForSingleObject(ov.hEvent, timeout_ms);
            if (w == WAIT_OBJECT_0) {
                ok = GetOverlappedResult(h, &ov, &bytes, FALSE);
            } else {
                CancelIoEx(h, &ov);
                WaitForSingleObject(ov.hEvent, 500);
                ok = FALSE;
            }
        }
    }
    CloseHandle(ov.hEvent);
    return ok ? 1 : 0;
}

static DWORD WINAPI vigem_notify_thread_fn(LPVOID arg) {
    vigem_x360_t *v = (vigem_x360_t *)arg;
    HANDLE ev = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!ev) return 0;

    while (!v->stop_notify && v->bus != INVALID_HANDLE_VALUE) {
        XUSB_REQUEST_NOTIFICATION_T n;
        memset(&n, 0, sizeof n);
        n.Size = sizeof n;
        n.SerialNo = v->serial;

        OVERLAPPED ov;
        memset(&ov, 0, sizeof ov);
        ov.hEvent = ev;
        ResetEvent(ev);

        DWORD bytes = 0;
        BOOL ok = DeviceIoControl(v->bus, IOCTL_XUSB_REQUEST_NOTIFICATION,
                                  &n, sizeof n, &n, sizeof n, &bytes, &ov);
        if (!ok) {
            DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                while (!v->stop_notify) {
                    DWORD w = WaitForSingleObject(ev, 100);
                    if (w == WAIT_OBJECT_0) {
                        ok = GetOverlappedResult(v->bus, &ov, &bytes, FALSE);
                        break;
                    }
                }
                if (v->stop_notify) {
                    CancelIoEx(v->bus, &ov);
                    WaitForSingleObject(ev, 300);
                    break;
                }
            } else {
                Sleep(100);
                continue;
            }
        }
        if (ok && !v->stop_notify) {
            v->last_large = n.LargeMotor;
            v->last_small = n.SmallMotor;
            if (n.LedNumber < 4) v->user_index = (int)n.LedNumber;
            if (v->rumble_cb) v->rumble_cb(n.LargeMotor, n.SmallMotor, n.LedNumber);
        }
    }
    CloseHandle(ev);
    return 0;
}

static int vigem_x360_open(vigem_x360_t *v, vigem_rumble_cb_t cb) {
    memset(v, 0, sizeof *v);
    v->bus = INVALID_HANDLE_VALUE;
    v->user_index = -1;
    v->rumble_cb = cb;

    char path[512];
    if (!vigem_find_bus_path(path, sizeof path)) return 0;

    HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;

    VIGEM_CHECK_VERSION_T ver;
    memset(&ver, 0, sizeof ver);
    ver.Size = sizeof ver;
    ver.Version = VIGEM_COMMON_VERSION;
    if (!vigem_ioctl_sync(h, IOCTL_VIGEM_CHECK_VERSION, &ver, sizeof ver, NULL, 0, 2000)) {
        CloseHandle(h);
        return 0;
    }

    /* Try serial slots 1..16 */
    ULONG serial = 0;
    for (ULONG s = 1; s <= 16; s++) {
        VIGEM_PLUGIN_TARGET_T plug;
        memset(&plug, 0, sizeof plug);
        plug.Size = sizeof plug;
        plug.SerialNo = s;
        plug.TargetType = 0; /* Xbox360Wired */
        plug.VendorId = 0x045Eu;
        plug.ProductId = 0x028Eu;
        if (vigem_ioctl_sync(h, IOCTL_VIGEM_PLUGIN_TARGET, &plug, sizeof plug, NULL, 0, 3000)) {
            serial = s;
            break;
        }
    }
    if (!serial) {
        CloseHandle(h);
        return 0;
    }

    /* Wait for XUSB PDO to finish enumerating (supported on ViGEmBus >= 1.17) */
    VIGEM_WAIT_READY_T wr;
    wr.Size = sizeof wr;
    wr.SerialNo = serial;
    vigem_ioctl_sync(h, IOCTL_VIGEM_WAIT_DEVICE_READY, &wr, sizeof wr, NULL, 0, 2500);

    XUSB_GET_USER_INDEX_T ui;
    memset(&ui, 0, sizeof ui);
    ui.Size = sizeof ui;
    ui.SerialNo = serial;
    if (vigem_ioctl_sync(h, IOCTL_XUSB_GET_USER_INDEX, &ui, sizeof ui, &ui, sizeof ui, 1000)) {
        if (ui.UserIndex < 4) v->user_index = (int)ui.UserIndex;
    }

    v->bus = h;
    v->serial = serial;
    v->active = 1;
    v->stop_notify = 0;
    v->notify_thread = CreateThread(NULL, 0, vigem_notify_thread_fn, v, 0, NULL);
    return 1;
}

static int vigem_x360_submit(vigem_x360_t *v, const XUSB_REPORT_T *rep) {
    if (!v || !v->active || v->bus == INVALID_HANDLE_VALUE) return 0;
    XUSB_SUBMIT_REPORT_T sub;
    sub.Size = sizeof sub;
    sub.SerialNo = v->serial;
    sub.Report = *rep;
    return vigem_ioctl_sync(v->bus, IOCTL_XUSB_SUBMIT_REPORT, &sub, sizeof sub, NULL, 0, 200);
}

static void vigem_x360_close(vigem_x360_t *v) {
    if (!v) return;
    if (v->active && v->bus != INVALID_HANDLE_VALUE) {
        XUSB_REPORT_T zero;
        memset(&zero, 0, sizeof zero);
        vigem_x360_submit(v, &zero);

        v->stop_notify = 1;
        CancelIoEx(v->bus, NULL);
        if (v->notify_thread) {
            WaitForSingleObject(v->notify_thread, 1000);
            CloseHandle(v->notify_thread);
            v->notify_thread = NULL;
        }

        VIGEM_UNPLUG_TARGET_T unp;
        unp.Size = sizeof unp;
        unp.SerialNo = v->serial;
        vigem_ioctl_sync(v->bus, IOCTL_VIGEM_UNPLUG_TARGET, &unp, sizeof unp, NULL, 0, 1500);
        CloseHandle(v->bus);
    }
    v->bus = INVALID_HANDLE_VALUE;
    v->active = 0;
    v->user_index = -1;
    v->last_large = 0;
    v->last_small = 0;
}
