/* qs_proto.h — Authentic Quansheng UV-K1 / UV-K5 V3 (F4HWN UV Studio v3/v4) serial protocol:
 *  - K5Viewer live 128x64 delta framebuffer + state flags (LEDs, flashlight, deep sleep)
 *  - Remote key injection (short & long press)
 *  - RF Log live & paginated history parser + CSV exporter
 *  - Runtime AB CD ... DC BA XOR-obfuscated commands:
 *      0x0514 Device Info, 0x051B/0x051D EEPROM (Calibration 0xB000, Logo 0xC000, Channels 0x0000/0x4000/0x8000),
 *      0x0527 RSSI, 0x0529 Battery ADC, 0x05DD Reboot,
 *      0x0730..0x0737 + 0x0760 Overlay App Manager & .app Installer (pooled 192-page allocator),
 *      0x0738..0x073F External Flash
 *  - Factory UV-K1 Bootloader flasher (0x0518 beacon, 0x0530 handshake, 0x0519/0x051A 256B pages) */
#pragma once
#include <stdint.h>
#include "qs_transport.h"

/* UV-K1 / UV-K5 key codes (App/driver/keyboard.h) */
enum {
    QS_KEY_0 = 0x00, QS_KEY_1, QS_KEY_2, QS_KEY_3, QS_KEY_4,
    QS_KEY_5, QS_KEY_6, QS_KEY_7, QS_KEY_8, QS_KEY_9,
    QS_KEY_MENU  = 0x0A,
    QS_KEY_UP    = 0x0B,  /* Left arrow on UV-K1 */
    QS_KEY_DOWN  = 0x0C,  /* Right arrow on UV-K1 */
    QS_KEY_EXIT  = 0x0D,
    QS_KEY_STAR  = 0x0E,
    QS_KEY_F     = 0x0F,
    QS_KEY_SIDE2 = 0x11,
    QS_KEY_SIDE1 = 0x12
};

/* K5Viewer frame flags */
#define QS_FLAG_DEEP_SLEEP  (1u << 0)
#define QS_FLAG_LED_RED     (1u << 1)
#define QS_FLAG_LED_GREEN   (1u << 2)
#define QS_FLAG_FLASHLIGHT  (1u << 3)

/* RF Log constants (js/rf-log.js) */
#define QS_RFLOG_MAX_ROWS   256
#define QS_RFLOG_CH_NONE    0xFFFFu
#define QS_RFLOG_BATT_UNK   0xFFu
#define QS_RFLOG_FLAG_TX    (1u << 0)
#define QS_RFLOG_FLAG_SESS  (1u << 3)
#define QS_RFLOG_ST_ACTIVE  (1u << 0)
#define QS_RFLOG_ST_TRAFFIC (1u << 1)
#define QS_RFLOG_ST_CLEAR   (1u << 2)
#define QS_RFLOG_ST_DIS     (1u << 3)

/* Runtime & Bootloader command IDs */
#define QS_CMD_DEV_INFO_REQ     0x0514u
#define QS_CMD_DEV_INFO_RESP    0x0515u
#define QS_CMD_BL_BEACON        0x0518u
#define QS_CMD_BL_PROG_FW       0x0519u
#define QS_CMD_BL_PROG_ACK      0x051Au
#define QS_CMD_READ_EEPROM      0x051Bu
#define QS_CMD_READ_EEPROM_RESP 0x051Cu
#define QS_CMD_WRITE_EEPROM     0x051Du
#define QS_CMD_WRITE_EEPROM_ACK 0x051Eu
#define QS_CMD_READ_RSSI        0x0527u
#define QS_CMD_READ_RSSI_RESP   0x0528u
#define QS_CMD_READ_ADC         0x0529u
#define QS_CMD_READ_ADC_RESP    0x052Au
#define QS_CMD_BL_UNLOCK        0x0530u
#define QS_CMD_REBOOT           0x05DDu
#define QS_CMD_APP_INFO         0x0730u
#define QS_CMD_APP_INFO_RESP    0x0731u
#define QS_CMD_APP_ERASE        0x0732u
#define QS_CMD_APP_ERASE_RESP   0x0733u
#define QS_CMD_APP_WRITE        0x0734u
#define QS_CMD_APP_WRITE_RESP   0x0735u
#define QS_CMD_APP_VALIDATE     0x0736u
#define QS_CMD_APP_VALIDATE_ACK 0x0737u
#define QS_CMD_FLASH_READ       0x0738u
#define QS_CMD_FLASH_READ_RESP  0x0739u
#define QS_CMD_ASSET_INFO       0x0750u
#define QS_CMD_ASSET_INFO_RESP  0x0751u
#define QS_CMD_ASSET_ERASE      0x0752u
#define QS_CMD_ASSET_ERASE_RESP 0x0753u
#define QS_CMD_ASSET_WRITE      0x0754u
#define QS_CMD_ASSET_WRITE_RESP 0x0755u
#define QS_CMD_ASSET_VALID      0x0756u
#define QS_CMD_ASSET_VALID_RESP 0x0757u
#define QS_CMD_APP_READ         0x0760u
#define QS_CMD_APP_READ_RESP    0x0761u

/* UV-K1 / UV-K5 V3 logical EEPROM map (App/driver/eeprom_compat.c) */
#define QS_K1_CH_FREQ_BASE      0x0000u   /* 1024 channels * 16 B */
#define QS_K1_CH_NAME_BASE      0x4000u   /* 1024 names * 16 B (10 ASCII chars) */
#define QS_K1_CH_ATTR_BASE      0x8000u   /* 1024 attributes * 2 B */
#define QS_K1_SETTINGS_BASE     0xA000u   /* Settings block */
#define QS_K1_CALIB_OFFSET      0xB000u   /* Calibration 512 B (PY25Q16 0x010000) */
#define QS_K1_CALIB_SIZE        512u
#define QS_K1_LOGO_OFFSET       0xC000u   /* Boot logo: 8 B "F4HWNLGO" + 1024 B ST7565 */
#define QS_K1_LOGO_HDR_SIZE     8u
#define QS_K1_LOGO_BMP_SIZE     1024u
#define QS_K1_LOGO_XFER_SIZE    1040u     /* ceil(1032/16)*16 */
#define QS_K1_EEPROM_DUMP_SIZE  0x2000u   /* First 8 KiB (first 512 channels) or settings */
#define QS_K1_EXTFLASH_SIZE     0x200000u /* 2 MiB PY25Q16 */
#define QS_K1_APP_BASE          0x08002800u
#define QS_K1_FLASH_END         0x08020000u
#define QS_K1_APP_SLOTS         96
#define QS_K1_APP_POOL_PAGES    192
#define QS_K1_APP_MAP_OFFSET    0x0064u
#define QS_K1_APP_MAP_MAX       64
#define QS_K1_APP_ASSET_OFFSET  0x0100u
#define QS_K1_APP_ASSET_MAX     0x0F00u
#define QS_K1_APP_CODE_OFFSET   0x1000u
#define QS_K1_MAX_CHANNELS      200       /* Fast browser covers M001..M200 (expandable to 1024) */

typedef struct {
    uint32_t frequency;        /* in 10 Hz units (e.g. 14550000 = 145.50000 MHz) */
    uint32_t sequence;
    uint16_t duration_s;
    uint16_t channel;          /* 0xFFFF = VFO */
    uint8_t  flags;            /* bit0=TX, bit3=POWER_ON session */
    uint8_t  meter;            /* S-meter or power index */
    uint8_t  batt_volt;        /* (600 + batt_volt) / 100.0 V, 0xFF=unknown */
    char     channel_name[12];
} qs_rflog_row_t;

typedef struct {
    char     version[20];
    uint8_t  has_custom_aes;
    uint8_t  in_lock_screen;
    uint32_t timestamp;
    uint16_t rssi;
    uint8_t  noise;
    uint8_t  glitch;
    uint16_t adc_voltage;
    uint16_t adc_current;
    int      valid;
} qs_devinfo_t;

typedef struct {
    uint8_t  slot;
    uint8_t  order;
    uint8_t  valid;
    uint16_t hdr_version;
    uint8_t  api_min;
    uint32_t code_size;
    uint16_t asset_size;
    uint16_t flags;
    char     name[20];
    char     version[20];
} qs_app_slot_t;

typedef struct {
    uint16_t index;            /* 0-based channel number (0..1023) */
    uint8_t  used;             /* 1 if active (band != 7 && freq_rx != 0 && != 0xFFFFFFFF) */
    uint32_t freq_rx;          /* 10 Hz units */
    uint32_t tx_offset;        /* 10 Hz units */
    uint8_t  offset_dir;       /* 0=OFF, 1=+, 2=- */
    uint8_t  modulation;       /* 0=FM, 1=AM, 2=USB */
    uint8_t  power;            /* 0=USER, 1..5=L1..L5, 6=MID, 7=HIGH */
    uint8_t  bandwidth;        /* 0=WIDE, 1=NARROW */
    uint8_t  tx_lock;          /* 0/1 */
    uint8_t  step;
    uint8_t  raw_extra[3];     /* bytes 8..10 (CTCSS/DCS codes) preserved on edit */
    uint16_t attr_val;         /* raw 16-bit ChannelAttributes_t */
    char     name[12];         /* 10 chars + NUL */
} qs_channel_t;

typedef struct {
    /* 128x64 monochrome LCD framebuffer (1024 bytes, bit y*128+x) */
    uint8_t  fb[1024];
    uint8_t  state_flags;
    uint32_t frames_rx;
    uint32_t fps;
    uint32_t fps_acc;
    uint32_t fps_t0_ms;
    int      fb_dirty;

    /* Stream reassembly buffer */
    uint8_t  rx_buf[8192];
    int      rx_len;

    /* RF Log state */
    uint8_t        rf_status;
    int            rf_enabled;
    int            rf_restart_pending;
    int            rf_has_live;
    qs_rflog_row_t rf_live;
    qs_rflog_row_t rf_rows[QS_RFLOG_MAX_ROWS];
    int            rf_count;

    /* Device info & session timestamp */
    qs_devinfo_t   info;
    uint32_t       session_ts;
} qs_state_t;

typedef void (*qs_progress_cb)(int done, int total, const char *msg, void *ud);

/* Core utilities */
uint16_t qs_crc16_ccitt(const uint8_t *data, int len);
uint32_t qs_crc32(const uint8_t *data, int len);
void     qs_state_init(qs_state_t *st);
uint8_t  qs_freq_to_band(uint32_t freq_10hz);

/* K5Viewer live stream + keypad */
int      qs_send_keepalive(qst_t *t, qs_state_t *st);
int      qs_send_key(qst_t *t, uint8_t key_code, int long_press);
int      qs_poll_stream(qst_t *t, qs_state_t *st);
static inline int qs_fb_pixel(const qs_state_t *st, int x, int y) {
    int idx = y * 128 + x;
    return (st->fb[idx >> 3] >> (idx & 7)) & 1;
}

/* ST7565 Boot Logo pixel helpers (column-major LSB-top: page=y/8, bit=y%8) */
static inline int qs_logo_get_px(const uint8_t logo1024[1024], int x, int y) {
    if ((unsigned)x >= 128 || (unsigned)y >= 64) return 0;
    return (logo1024[(y >> 3) * 128 + x] >> (y & 7)) & 1;
}
static inline void qs_logo_set_px(uint8_t logo1024[1024], int x, int y, int on) {
    if ((unsigned)x >= 128 || (unsigned)y >= 64) return;
    int idx = (y >> 3) * 128 + x;
    if (on) logo1024[idx] |= (uint8_t)(1u << (y & 7));
    else    logo1024[idx] &= (uint8_t)~(1u << (y & 7));
}

/* RF Log formatting helpers */
void     qs_format_freq(uint32_t freq_10hz, char *out, int cap);
void     qs_format_meter(uint8_t flags, uint8_t meter, char *out, int cap);
void     qs_format_batt(uint8_t batt_volt, char *out, int cap);
int      qs_rflog_export_csv(const qs_state_t *st, const char *path);

/* Runtime commands (AB CD ... DC BA) */
int      qs_cmd_device_info(qst_t *t, qs_state_t *st);
int      qs_cmd_read_telemetry(qst_t *t, qs_state_t *st);
int      qs_cmd_reboot(qst_t *t);
int      qs_cmd_read_eeprom(qst_t *t, qs_state_t *st, uint16_t offset, uint8_t *out, uint16_t len, qs_progress_cb cb, void *ud);
int      qs_cmd_write_eeprom(qst_t *t, qs_state_t *st, uint16_t offset, const uint8_t *data, uint16_t len, qs_progress_cb cb, void *ud);
int      qs_cmd_dump_ext_flash(qst_t *t, qs_state_t *st, const char *out_path, uint32_t total_len, qs_progress_cb cb, void *ud);

/* Boot Logo (0xC000: "F4HWNLGO" + 1024 B ST7565) */
int      qs_cmd_read_logo(qst_t *t, qs_state_t *st, uint8_t out_bmp1024[1024], int *magic_ok, qs_progress_cb cb, void *ud);
int      qs_cmd_write_logo(qst_t *t, qs_state_t *st, const uint8_t bmp1024[1024], qs_progress_cb cb, void *ud);
int      qs_logo_load_bmp_file(const char *path, uint8_t out_bmp1024[1024], int threshold, int invert);
int      qs_logo_save_bmp_file(const char *path, const uint8_t bmp1024[1024]);

/* Channels Reader / Quick Editor (UV-K1 logical EEPROM 0x0000 / 0x4000 / 0x8000) */
int      qs_cmd_read_channels(qst_t *t, qs_state_t *st, int start_ch, int count, qs_channel_t *out, qs_progress_cb cb, void *ud);
int      qs_cmd_write_channel(qst_t *t, qs_state_t *st, const qs_channel_t *ch);
int      qs_cmd_delete_channel(qst_t *t, qs_state_t *st, uint16_t index);

/* Overlay App Manager & .app Installer (0x0730..0x0737 + 0x0760) */
int      qs_cmd_scan_apps(qst_t *t, qs_state_t *st, qs_app_slot_t *out, int max_out, qs_progress_cb cb, void *ud);
int      qs_cmd_erase_app_slot(qst_t *t, qs_state_t *st, uint8_t slot);
int      qs_cmd_install_app_blob(qst_t *t, qs_state_t *st, const uint8_t *blob, uint32_t len, int *out_slot, qs_progress_cb cb, void *ud, char *err, int err_cap);

/* UV-K1 Factory Bootloader Flasher (supports plain .bin AND F4HWN v7/v8 FWAT+FWA1 packages!) */
int      qs_validate_k1_firmware(const uint8_t *fw, uint32_t len, char *err, int err_cap);
int      qs_flash_k1_firmware(qst_t *t, qs_state_t *st, const uint8_t *fw, uint32_t len, qs_progress_cb cb, void *ud, char *err, int err_cap);
int      qs_install_k1_assets(qst_t *t, qs_state_t *st, const uint8_t *fw, uint32_t len, qs_progress_cb cb, void *ud, char *err, int err_cap);
