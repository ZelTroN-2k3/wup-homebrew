/* qs_proto.c — Authentic Quansheng UV-K1 / UV-K5 V3 (F4HWN UV Studio) serial protocol */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wup.h"
#include "fs.h"
#include "qs_proto.h"

static const uint8_t OBFUSCATION[16] = {
    0x16, 0x6C, 0x14, 0xE6, 0x2E, 0x91, 0x0D, 0x40,
    0x21, 0x35, 0xD5, 0x40, 0x13, 0x03, 0xE9, 0x80
};

static const uint8_t LOGO_MAGIC[8] = { 'F', '4', 'H', 'W', 'N', 'L', 'G', 'O' };

static uint16_t rd16le(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t rd32le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void wr16le(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)(v >> 8); }
static void wr32le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF); p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static void xor_obfuscate(uint8_t *buf, int len) {
    for (int i = 0; i < len; i++) buf[i] ^= OBFUSCATION[i & 15];
}

uint16_t qs_crc16_ccitt(const uint8_t *data, int len) {
    uint16_t crc = 0;
    for (int i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

uint32_t qs_crc32(const uint8_t *data, int len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (int i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return ~crc;
}

uint8_t qs_freq_to_band(uint32_t f) {
    /* Matches App/frequencies.c frequencyBandTable (10 Hz units) */
    if (f < 10800000u) return 0; /* BAND1_50MHz  (18..108 MHz) */
    if (f < 13700000u) return 1; /* BAND2_108MHz (108..137 MHz) */
    if (f < 17400000u) return 2; /* BAND3_137MHz (137..174 MHz) */
    if (f < 35000000u) return 3; /* BAND4_174MHz (174..350 MHz) */
    if (f < 40000000u) return 4; /* BAND5_350MHz (350..400 MHz) */
    if (f < 47000000u) return 5; /* BAND6_400MHz (400..470 MHz) */
    return 6;                    /* BAND7_470MHz (470..1300 MHz) */
}

void qs_state_init(qs_state_t *st) {
    memset(st, 0, sizeof(*st));
    st->rf_restart_pending = 1;
    st->session_ts = 0x64575550u;
    st->fps_t0_ms = wup_us() / 1000u;
}

/* ===================== Packet Framing (AB CD ... DC BA) ===================== */
static int qs_send_packet(qst_t *t, uint16_t msg_type, const uint8_t *data, uint16_t data_len) {
    uint16_t payload_len = (uint16_t)(4u + data_len);
    uint16_t msg_len = (uint16_t)(payload_len + (payload_len & 1u));
    if (msg_len > 520) return -1;

    uint8_t pkt[540];
    memset(pkt, 0, (size_t)(8u + msg_len));
    pkt[0] = 0xAB;
    pkt[1] = 0xCD;
    wr16le(pkt + 2, msg_len);
    wr16le(pkt + 4, msg_type);
    wr16le(pkt + 6, data_len);
    if (data && data_len > 0) memcpy(pkt + 8, data, data_len);

    uint16_t crc = qs_crc16_ccitt(pkt + 4, (int)msg_len);
    wr16le(pkt + 4 + msg_len, crc);
    xor_obfuscate(pkt + 4, (int)msg_len + 2);
    pkt[6 + msg_len] = 0xDC;
    pkt[7 + msg_len] = 0xBA;

    return qst_write(t, pkt, (int)(8u + msg_len)) == (int)(8u + msg_len) ? 0 : -1;
}

static int qs_pop_packet(uint8_t *buf, int *len, uint16_t *out_type, uint8_t *out_data, uint16_t *out_len, uint16_t max_out) {
    while (*len >= 2) {
        int start = -1;
        for (int i = 0; i < *len - 1; i++) {
            if (buf[i] == 0xAB && buf[i + 1] == 0xCD) { start = i; break; }
        }
        if (start < 0) {
            if (buf[*len - 1] == 0xAB) { buf[0] = 0xAB; *len = 1; }
            else *len = 0;
            return 0;
        }
        if (start > 0) {
            memmove(buf, buf + start, (size_t)(*len - start));
            *len -= start;
        }
        if (*len < 8) return 0;

        uint16_t msg_len = rd16le(buf + 2);
        if (msg_len < 4 || msg_len > 520) {
            memmove(buf, buf + 2, (size_t)(*len - 2));
            *len -= 2;
            continue;
        }
        int pkt_len = (int)msg_len + 8;
        if (*len < pkt_len) return 0;

        if (buf[pkt_len - 2] != 0xDC || buf[pkt_len - 1] != 0xBA) {
            memmove(buf, buf + 2, (size_t)(*len - 2));
            *len -= 2;
            continue;
        }

        uint8_t dec[524];
        memcpy(dec, buf + 4, (size_t)(msg_len + 2));
        uint8_t wire_crc0 = buf[pkt_len - 4], wire_crc1 = buf[pkt_len - 3];
        xor_obfuscate(dec, (int)msg_len + 2);

        memmove(buf, buf + pkt_len, (size_t)(*len - pkt_len));
        *len -= pkt_len;

        uint16_t rx_crc = rd16le(dec + msg_len);
        int placeholder = (rx_crc == 0xFFFFu) || (wire_crc0 == 0xFF && wire_crc1 == 0xFF);
        if (!placeholder && qs_crc16_ccitt(dec, (int)msg_len) != rx_crc) {
            continue;
        }

        uint16_t mtype = rd16le(dec);
        uint16_t dlen  = rd16le(dec + 2);
        if (dlen > msg_len - 4u) continue;
        if (dlen > max_out) dlen = max_out;
        if (out_type) *out_type = mtype;
        if (out_len)  *out_len = dlen;
        if (out_data && dlen > 0) memcpy(out_data, dec + 4, dlen);
        return 1;
    }
    return 0;
}

static int qs_wait_reply(qst_t *t, uint16_t expected_type, uint8_t *out_data, uint16_t *out_len, uint16_t max_out, int timeout_ms) {
    uint8_t buf[1024];
    int blen = 0;
    uint32_t t0 = wup_us();
    while ((int)((wup_us() - t0) / 1000u) < timeout_ms) {
        if (!t->open) return -1;
        if (blen < (int)sizeof(buf)) {
            int n = qst_read(t, buf + blen, (int)sizeof(buf) - blen, 10);
            if (n < 0) return -1;
            if (n > 0) blen += n;
        }
        for (;;) {
            uint16_t rtype = 0, rlen = 0;
            int r = qs_pop_packet(buf, &blen, &rtype, out_data, &rlen, max_out);
            if (r <= 0) break;
            if (rtype == expected_type) {
                if (out_len) *out_len = rlen;
                return 0;
            }
        }
    }
    return -1;
}

/* ===================== K5Viewer Live Stream + RF Log ===================== */
int qs_send_keepalive(qst_t *t, qs_state_t *st) {
    if (!t->open || t->mode == QST_DEMO) return 0;
    const uint8_t ka[4] = { 0x55, 0xAA, 0x00, 0x00 };
    uint8_t feat = 0x01u | 0x02u | (st->rf_restart_pending ? 0x80u : 0x00u);
    const uint8_t fk[4] = { 0x55, 0xAA, 0x05, feat };
    if (qst_write(t, ka, 4) != 4) return -1;
    if (qst_write(t, fk, 4) != 4) return -1;
    st->rf_restart_pending = 0;
    return 0;
}

int qs_send_key(qst_t *t, uint8_t key_code, int long_press) {
    if (!t->open) return -1;
    if (t->mode == QST_DEMO) return 0;
    uint8_t pkt[4] = { 0xAA, 0x55, (uint8_t)(long_press ? 0x04 : 0x03), key_code };
    return qst_write(t, pkt, 4) == 4 ? 0 : -1;
}

static void parse_rf_row(const uint8_t *p, qs_rflog_row_t *r) {
    memset(r, 0, sizeof(*r));
    r->frequency  = rd32le(p + 0);
    r->sequence   = rd32le(p + 4);
    r->duration_s = rd16le(p + 8);
    r->channel    = rd16le(p + 10);
    r->flags      = p[12];
    r->meter      = p[13];
    r->batt_volt  = p[14];
    int k = 0;
    for (int i = 0; i < 10; i++) {
        uint8_t c = p[15 + i];
        if (c == 0) break;
        if (c >= 32 && c <= 126) r->channel_name[k++] = (char)c;
    }
    while (k > 0 && r->channel_name[k - 1] == ' ') k--;
    r->channel_name[k] = 0;
}

static void merge_rf_row(qs_state_t *st, const qs_rflog_row_t *row) {
    if (row->frequency == 0 && !(row->flags & QS_RFLOG_FLAG_SESS)) return;
    for (int i = 0; i < st->rf_count; i++) {
        if (st->rf_rows[i].sequence == row->sequence) {
            st->rf_rows[i] = *row;
            return;
        }
    }
    int pos = st->rf_count;
    for (int i = 0; i < st->rf_count; i++) {
        if (row->sequence > st->rf_rows[i].sequence) { pos = i; break; }
    }
    if (pos >= QS_RFLOG_MAX_ROWS) return;
    int move = (st->rf_count < QS_RFLOG_MAX_ROWS) ? st->rf_count - pos : QS_RFLOG_MAX_ROWS - 1 - pos;
    if (move > 0) memmove(&st->rf_rows[pos + 1], &st->rf_rows[pos], (size_t)move * sizeof(qs_rflog_row_t));
    st->rf_rows[pos] = *row;
    if (st->rf_count < QS_RFLOG_MAX_ROWS) st->rf_count++;
}

static void handle_rf_main(qs_state_t *st, const uint8_t *p, int len) {
    if (len < 4 || p[0] != 2) return;
    st->rf_status = p[1];
    if (st->rf_status & QS_RFLOG_ST_DIS) {
        st->rf_enabled = 0;
        st->rf_has_live = 0;
        return;
    }
    st->rf_enabled = 1;
    if (len < 4 + 25 * 65) return;
    if ((st->rf_status & QS_RFLOG_ST_CLEAR) || !(st->rf_status & QS_RFLOG_ST_TRAFFIC)) {
        st->rf_count = 0;
    }
    int count = p[2];
    if (count > 64) count = 64;
    qs_rflog_row_t live;
    parse_rf_row(p + 4, &live);
    st->rf_has_live = (live.frequency > 0 && (st->rf_status & QS_RFLOG_ST_ACTIVE)) ? 1 : 0;
    if (st->rf_has_live) st->rf_live = live;

    for (int i = 0; i < count; i++) {
        qs_rflog_row_t r;
        parse_rf_row(p + 4 + 25 * (i + 1), &r);
        merge_rf_row(st, &r);
    }
}

static void handle_rf_history(qs_state_t *st, const uint8_t *p, int len) {
    if (len < 25 * 64) return;
    st->rf_enabled = 1;
    for (int i = 0; i < 64; i++) {
        qs_rflog_row_t r;
        parse_rf_row(p + 25 * i, &r);
        merge_rf_row(st, &r);
    }
}

int qs_poll_stream(qst_t *t, qs_state_t *st) {
    if (!t->open || t->mode == QST_DEMO) return 0;

    /* Drain available bursts cleanly (up to 4 reads) for lowest Live Viewer latency */
    for (int pass = 0; pass < 4; pass++) {
        int room = (int)sizeof(st->rx_buf) - st->rx_len;
        if (room <= 0) break;
        int n = qst_read(t, st->rx_buf + st->rx_len, room, 0);
        if (n < 0) return -1;
        if (n == 0) break;
        st->rx_len += n;
    }

    int got_any = 0;
    int pos = 0;
    while (pos < st->rx_len - 4) {
        if (st->rx_buf[pos] == 0xAB && st->rx_buf[pos + 1] == 0xCD) {
            if (pos + 4 > st->rx_len) break;
            uint16_t mlen = rd16le(st->rx_buf + pos + 2);
            if (mlen >= 4 && mlen <= 520) {
                int plen = (int)mlen + 8;
                if (pos + plen > st->rx_len) break;
                if (st->rx_buf[pos + plen - 2] == 0xDC && st->rx_buf[pos + plen - 1] == 0xBA) {
                    uint8_t dec[524];
                    memcpy(dec, st->rx_buf + pos + 4, (size_t)(mlen + 2));
                    xor_obfuscate(dec, (int)mlen + 2);
                    if (rd16le(dec) == QS_CMD_DEV_INFO_RESP && rd16le(dec + 2) >= 16) {
                        memset(st->info.version, 0, sizeof(st->info.version));
                        memcpy(st->info.version, dec + 4, 16);
                        st->info.valid = 1;
                    }
                    pos += plen;
                    continue;
                }
            }
            pos++;
            continue;
        }

        int has_marker = 0;
        uint8_t flags = st->state_flags;
        int hstart = pos;
        if ((st->rx_buf[pos] & 0xF0u) == 0xF0u && pos + 2 < st->rx_len &&
            st->rx_buf[pos + 1] == 0xAA && st->rx_buf[pos + 2] == 0x55) {
            has_marker = 1;
            flags = st->rx_buf[pos] & 0x0Fu;
            hstart = pos + 1;
        }

        if (hstart + 5 > st->rx_len) break;

        if (st->rx_buf[hstart] == 0xAA && st->rx_buf[hstart + 1] == 0x55) {
            uint8_t type = st->rx_buf[hstart + 2];
            int size = ((int)st->rx_buf[hstart + 3] << 8) | st->rx_buf[hstart + 4];
            if (size > 8192) { pos++; continue; }
            int total = (has_marker ? 1 : 0) + 5 + size + 1;
            if (pos + total > st->rx_len) break;
            if (st->rx_buf[pos + total - 1] != 0x0A) { pos++; continue; }

            const uint8_t *pl = st->rx_buf + hstart + 5;
            if (type == 0x01 && size == 1024) {
                memcpy(st->fb, pl, 1024);
                st->state_flags = flags;
                st->fb_dirty = 1;
                st->frames_rx++;
                st->fps_acc++;
                got_any = 1;
            } else if (type == 0x02 && (size % 9) == 0) {
                for (int i = 0; i + 9 <= size; i += 9) {
                    uint8_t cidx = pl[i];
                    if (cidx < 128) memcpy(st->fb + (int)cidx * 8, pl + i + 1, 8);
                }
                st->state_flags = flags;
                st->fb_dirty = 1;
                st->frames_rx++;
                st->fps_acc++;
                got_any = 1;
            } else if (type == 0x05) {
                handle_rf_main(st, pl, size);
                got_any = 1;
            } else if (type == 0x06) {
                handle_rf_history(st, pl, size);
                got_any = 1;
            }
            pos += total;
        } else {
            pos++;
        }
    }

    if (pos > 0) {
        memmove(st->rx_buf, st->rx_buf + pos, (size_t)(st->rx_len - pos));
        st->rx_len -= pos;
    } else if (st->rx_len >= (int)sizeof(st->rx_buf) - 16) {
        st->rx_len = 0;
    }

    uint32_t now_ms = wup_us() / 1000u;
    if (now_ms - st->fps_t0_ms >= 1000u) {
        st->fps = st->fps_acc;
        st->fps_acc = 0;
        st->fps_t0_ms = now_ms;
    }
    return got_any;
}

/* ===================== RF Log Formatting & CSV Export ===================== */
void qs_format_freq(uint32_t freq_10hz, char *out, int cap) {
    if (!freq_10hz) { snprintf(out, (size_t)cap, "---.-----"); return; }
    snprintf(out, (size_t)cap, "%u.%05u", (unsigned)(freq_10hz / 100000u), (unsigned)(freq_10hz % 100000u));
}

void qs_format_meter(uint8_t flags, uint8_t meter, char *out, int cap) {
    static const char *PWR[8] = { "USER", "LOW1", "LOW2", "LOW3", "LOW4", "LOW5", "MID", "HIGH" };
    if (meter == 0xFF) { snprintf(out, (size_t)cap, "-"); return; }
    if (flags & QS_RFLOG_FLAG_TX) {
        snprintf(out, (size_t)cap, "%s", meter < 8 ? PWR[meter] : "TX");
    } else {
        int s = meter < 1 ? 1 : meter;
        if (s > 9) snprintf(out, (size_t)cap, "S9+%02d", s - 9);
        else       snprintf(out, (size_t)cap, "S%d", s);
    }
}

void qs_format_batt(uint8_t batt_volt, char *out, int cap) {
    if (batt_volt == QS_RFLOG_BATT_UNK) { snprintf(out, (size_t)cap, "-"); return; }
    int cv = 600 + (int)batt_volt;
    snprintf(out, (size_t)cap, "%d.%02dV", cv / 100, cv % 100);
}

int qs_rflog_export_csv(const qs_state_t *st, const char *path) {
    if (!wup_fs_ok()) return -1;
    if (fs_stream_open(path) != 0) return -1;
    const char *hdr = "sequence,event,frequency_mhz,duration_s,channel,channel_name,signal_or_power,battery_v\r\n";
    if (fs_stream_write(hdr, (uint32_t)strlen(hdr)) != 0) { fs_stream_close(); return -1; }
    char line[160], fbuf[20], mbuf[16], bbuf[16];
    for (int i = st->rf_count - 1; i >= 0; i--) {
        const qs_rflog_row_t *r = &st->rf_rows[i];
        int is_sess = (r->flags & QS_RFLOG_FLAG_SESS) != 0;
        if (is_sess) {
            snprintf(line, sizeof(line), "%u,POWER_ON,,,,,,\r\n", (unsigned)r->sequence);
        } else {
            qs_format_freq(r->frequency, fbuf, sizeof(fbuf));
            qs_format_meter(r->flags, r->meter, mbuf, sizeof(mbuf));
            qs_format_batt(r->batt_volt, bbuf, sizeof(bbuf));
            char chbuf[12];
            if (r->channel == QS_RFLOG_CH_NONE) chbuf[0] = 0;
            else snprintf(chbuf, sizeof(chbuf), "%u", (unsigned)(r->channel + 1));
            snprintf(line, sizeof(line), "%u,%s,%s,%u,%s,%s,%s,%s\r\n",
                     (unsigned)r->sequence,
                     (r->flags & QS_RFLOG_FLAG_TX) ? "TX" : "RX",
                     fbuf, (unsigned)r->duration_s, chbuf, r->channel_name, mbuf, bbuf);
        }
        if (fs_stream_write(line, (uint32_t)strlen(line)) != 0) { fs_stream_close(); return -1; }
    }
    return fs_stream_close();
}

/* ===================== Runtime Commands ===================== */
int qs_cmd_device_info(qst_t *t, qs_state_t *st) {
    if (!t->open) return -1;
    if (t->mode == QST_DEMO) {
        strcpy(st->info.version, "F4HWN v7.0.0 K1");
        st->info.has_custom_aes = 0;
        st->info.in_lock_screen = 0;
        st->info.rssi = 148;
        st->info.noise = 18;
        st->info.glitch = 4;
        st->info.adc_voltage = 812;
        st->info.valid = 1;
        return 0;
    }
    qst_flush_rx(t);
    st->session_ts = wup_us() ^ 0x55AA1234u;
    uint8_t pl[4];
    wr32le(pl, st->session_ts);
    if (qs_send_packet(t, QS_CMD_DEV_INFO_REQ, pl, 4) != 0) return -1;

    uint8_t resp[64];
    uint16_t rlen = 0;
    if (qs_wait_reply(t, QS_CMD_DEV_INFO_RESP, resp, &rlen, sizeof(resp), 1200) != 0) return -1;
    if (rlen < 18) return -1;
    memset(st->info.version, 0, sizeof(st->info.version));
    memcpy(st->info.version, resp, 16);
    st->info.has_custom_aes = resp[16];
    st->info.in_lock_screen = resp[17];
    st->info.timestamp = st->session_ts;
    st->info.valid = 1;
    return 0;
}

int qs_cmd_read_telemetry(qst_t *t, qs_state_t *st) {
    if (!t->open) return -1;
    if (t->mode == QST_DEMO) {
        st->info.rssi = (uint16_t)(120 + (wup_us() / 100000u) % 60);
        st->info.noise = 16;
        st->info.glitch = 3;
        st->info.adc_voltage = 810;
        return 0;
    }
    uint8_t resp[16];
    uint16_t rlen = 0;
    if (qs_send_packet(t, QS_CMD_READ_RSSI, NULL, 0) == 0 &&
        qs_wait_reply(t, QS_CMD_READ_RSSI_RESP, resp, &rlen, sizeof(resp), 500) == 0 && rlen >= 4) {
        st->info.rssi   = rd16le(resp);
        st->info.noise  = resp[2];
        st->info.glitch = resp[3];
    }
    if (qs_send_packet(t, QS_CMD_READ_ADC, NULL, 0) == 0 &&
        qs_wait_reply(t, QS_CMD_READ_ADC_RESP, resp, &rlen, sizeof(resp), 500) == 0 && rlen >= 4) {
        st->info.adc_voltage = rd16le(resp);
        st->info.adc_current = rd16le(resp + 2);
    }
    return 0;
}

int qs_cmd_reboot(qst_t *t) {
    if (!t->open) return -1;
    if (t->mode == QST_DEMO) return 0;
    return qs_send_packet(t, QS_CMD_REBOOT, NULL, 0);
}

int qs_cmd_read_eeprom(qst_t *t, qs_state_t *st, uint16_t offset, uint8_t *out, uint16_t len, qs_progress_cb cb, void *ud) {
    if (!t->open || !out || len == 0) return -1;
    if (t->mode == QST_DEMO) {
        for (uint16_t i = 0; i < len; i++) out[i] = (uint8_t)((offset + i) ^ 0xA5u);
        if (cb) cb((int)len, (int)len, "Simulation EEPROM OK", ud);
        return 0;
    }
    if (!st->info.valid && qs_cmd_device_info(t, st) != 0) return -1;

    uint16_t done = 0;
    while (done < len) {
        uint8_t chunk = (uint8_t)((len - done > 128u) ? 128u : (len - done));
        uint8_t req[8];
        wr16le(req + 0, (uint16_t)(offset + done));
        req[2] = chunk;
        req[3] = 0;
        wr32le(req + 4, st->session_ts);

        int ok = 0;
        for (int tries = 0; tries < 3 && !ok; tries++) {
            if (qs_send_packet(t, QS_CMD_READ_EEPROM, req, 8) != 0) continue;
            uint8_t resp[144];
            uint16_t rlen = 0;
            if (qs_wait_reply(t, QS_CMD_READ_EEPROM_RESP, resp, &rlen, sizeof(resp), 800) == 0 &&
                rlen >= (uint16_t)(4u + chunk) && rd16le(resp) == (uint16_t)(offset + done)) {
                memcpy(out + done, resp + 4, chunk);
                ok = 1;
            }
        }
        if (!ok) return -1;
        done += chunk;
        if (cb) cb((int)done, (int)len, "Lecture EEPROM...", ud);
    }
    return 0;
}

int qs_cmd_write_eeprom(qst_t *t, qs_state_t *st, uint16_t offset, const uint8_t *data, uint16_t len, qs_progress_cb cb, void *ud) {
    if (!t->open || !data || len == 0) return -1;
    if (t->mode == QST_DEMO) {
        if (cb) cb((int)len, (int)len, "Simulation ecriture EEPROM OK", ud);
        return 0;
    }
    if (!st->info.valid && qs_cmd_device_info(t, st) != 0) return -1;

    uint16_t done = 0;
    while (done < len) {
        uint8_t chunk = (uint8_t)((len - done > 64u) ? 64u : (len - done));
        uint8_t req[8 + 64];
        wr16le(req + 0, (uint16_t)(offset + done));
        req[2] = chunk;
        req[3] = 1;
        wr32le(req + 4, st->session_ts);
        memcpy(req + 8, data + done, chunk);

        int ok = 0;
        for (int tries = 0; tries < 3 && !ok; tries++) {
            if (qs_send_packet(t, QS_CMD_WRITE_EEPROM, req, (uint16_t)(8u + chunk)) != 0) continue;
            uint8_t resp[16];
            uint16_t rlen = 0;
            if (qs_wait_reply(t, QS_CMD_WRITE_EEPROM_ACK, resp, &rlen, sizeof(resp), 1200) == 0 &&
                rlen >= 2 && rd16le(resp) == (uint16_t)(offset + done)) {
                ok = 1;
            }
        }
        if (!ok) return -1;
        done += chunk;
        if (cb) cb((int)done, (int)len, "Ecriture EEPROM...", ud);
    }
    return 0;
}

int qs_cmd_dump_ext_flash(qst_t *t, qs_state_t *st, const char *out_path, uint32_t total_len, qs_progress_cb cb, void *ud) {
    if (!t->open || !wup_fs_ok()) return -1;
    if (t->mode == QST_DEMO) {
        if (fs_stream_open(out_path) != 0) return -1;
        uint8_t z[256];
        memset(z, 0xFF, sizeof(z));
        for (int i = 0; i < 16; i++) fs_stream_write(z, sizeof(z));
        fs_stream_close();
        if (cb) cb((int)total_len, (int)total_len, "Dump Flash simule (4 Ko)", ud);
        return 0;
    }
    if (!st->info.valid && qs_cmd_device_info(t, st) != 0) return -1;
    if (fs_stream_open(out_path) != 0) return -1;

    uint32_t addr = 0;
    while (addr < total_len) {
        uint16_t chunk = (uint16_t)((total_len - addr > 128u) ? 128u : (total_len - addr));
        uint8_t req[10];
        wr32le(req + 0, addr);
        wr16le(req + 4, chunk);
        wr32le(req + 6, st->session_ts);

        int ok = 0;
        uint8_t resp[144];
        uint16_t rlen = 0;
        for (int tries = 0; tries < 3 && !ok; tries++) {
            if (qs_send_packet(t, QS_CMD_FLASH_READ, req, 10) != 0) continue;
            if (qs_wait_reply(t, QS_CMD_FLASH_READ_RESP, resp, &rlen, sizeof(resp), 800) == 0 &&
                rlen >= (uint16_t)(7u + chunk) && rd32le(resp) == addr && resp[6] == 0) {
                ok = 1;
            }
        }
        if (!ok || fs_stream_write(resp + 7, chunk) != 0) {
            fs_stream_close();
            return -1;
        }
        addr += chunk;
        if (cb && ((addr & 0xFFFu) == 0 || addr == total_len)) {
            cb((int)(addr >> 10), (int)(total_len >> 10), "Dump Flash externe...", ud);
        }
    }
    return fs_stream_close();
}

/* ===================== Boot Logo (0xC000: "F4HWNLGO" + 1024 B ST7565) ===================== */
int qs_cmd_read_logo(qst_t *t, qs_state_t *st, uint8_t out_bmp1024[1024], int *magic_ok, qs_progress_cb cb, void *ud) {
    if (!t->open || !out_bmp1024) return -1;
    if (t->mode == QST_DEMO) {
        memset(out_bmp1024, 0, 1024);
        /* Draw simple frame + wave pattern in demo mode */
        for (int x = 4; x < 124; x++) { qs_logo_set_px(out_bmp1024, x, 4, 1); qs_logo_set_px(out_bmp1024, x, 59, 1); }
        for (int y = 4; y < 60; y++)  { qs_logo_set_px(out_bmp1024, 4, y, 1); qs_logo_set_px(out_bmp1024, 123, y, 1); }
        for (int x = 16; x < 112; x++) {
            int y = 32 + (((x * 3) & 31) < 16 ? ((x * 3) & 15) - 8 : 8 - ((x * 3) & 15));
            qs_logo_set_px(out_bmp1024, x, y, 1);
            qs_logo_set_px(out_bmp1024, x, y + 1, 1);
        }
        if (magic_ok) *magic_ok = 1;
        if (cb) cb(1040, 1040, "Logo simule lu", ud);
        return 0;
    }
    uint8_t buf[QS_K1_LOGO_XFER_SIZE];
    if (qs_cmd_read_eeprom(t, st, QS_K1_LOGO_OFFSET, buf, QS_K1_LOGO_XFER_SIZE, cb, ud) != 0) return -1;
    if (magic_ok) *magic_ok = (memcmp(buf, LOGO_MAGIC, 8) == 0) ? 1 : 0;
    memcpy(out_bmp1024, buf + QS_K1_LOGO_HDR_SIZE, QS_K1_LOGO_BMP_SIZE);
    return 0;
}

int qs_cmd_write_logo(qst_t *t, qs_state_t *st, const uint8_t bmp1024[1024], qs_progress_cb cb, void *ud) {
    if (!t->open || !bmp1024) return -1;
    if (t->mode == QST_DEMO) {
        if (cb) cb(1040, 1040, "Simulation ecriture Logo OK", ud);
        return 0;
    }
    uint8_t buf[QS_K1_LOGO_XFER_SIZE];
    memset(buf, 0, sizeof(buf));
    memcpy(buf, LOGO_MAGIC, QS_K1_LOGO_HDR_SIZE);
    memcpy(buf + QS_K1_LOGO_HDR_SIZE, bmp1024, QS_K1_LOGO_BMP_SIZE);
    /* Write in 16-byte chunks matching UV Studio's logoStorage.chunkSize */
    if (!st->info.valid && qs_cmd_device_info(t, st) != 0) return -1;
    for (uint16_t off = 0; off < QS_K1_LOGO_XFER_SIZE; off += 16u) {
        if (qs_cmd_write_eeprom(t, st, (uint16_t)(QS_K1_LOGO_OFFSET + off), buf + off, 16u, NULL, NULL) != 0)
            return -1;
        if (cb && ((off & 63u) == 0 || off + 16u >= QS_K1_LOGO_XFER_SIZE)) {
            cb((int)(off + 16u), (int)QS_K1_LOGO_XFER_SIZE, "Envoi Logo 0xC000...", ud);
        }
    }
    return 0;
}

int qs_logo_load_bmp_file(const char *path, uint8_t out_bmp1024[1024], int threshold, int invert) {
    int sz = fs_filesize(path);
    if (sz <= 0 || sz > 262144) return -1;
    if (sz == 1024) {
        /* Raw ST7565 1024-byte logo */
        return fs_read(path, 0, out_bmp1024, 1024) == 1024 ? 0 : -1;
    }
    uint8_t *raw = (uint8_t *)malloc((size_t)sz);
    if (!raw) return -1;
    if (fs_read(path, 0, raw, (uint32_t)sz) != sz) { free(raw); return -1; }
    if (sz < 54 || raw[0] != 'B' || raw[1] != 'M') { free(raw); return -1; }

    uint32_t pix_off = rd32le(raw + 10);
    int32_t  w       = (int32_t)rd32le(raw + 18);
    int32_t  h_raw   = (int32_t)rd32le(raw + 22);
    uint16_t bpp     = rd16le(raw + 28);
    uint32_t comp    = rd32le(raw + 30);
    int top_down     = h_raw < 0;
    int32_t  h       = top_down ? -h_raw : h_raw;

    if (w <= 0 || h <= 0 || comp != 0 || (bpp != 24 && bpp != 32 && bpp != 1)) {
        free(raw); return -1;
    }

    memset(out_bmp1024, 0, 1024);
    int row_stride = ((w * bpp + 31) / 32) * 4;
    for (int dy = 0; dy < 64; dy++) {
        int sy = (dy * h) / 64;
        int file_y = top_down ? sy : (h - 1 - sy);
        uint32_t row_off = pix_off + (uint32_t)file_y * (uint32_t)row_stride;
        if (row_off >= (uint32_t)sz) continue;
        for (int dx = 0; dx < 128; dx++) {
            int sx = (dx * w) / 128;
            int lum = 255;
            if (bpp == 24 || bpp == 32) {
                uint32_t p = row_off + (uint32_t)sx * (uint32_t)(bpp / 8);
                if (p + 2 < (uint32_t)sz) {
                    lum = (raw[p + 2] * 77 + raw[p + 1] * 150 + raw[p + 0] * 29) >> 8;
                }
            } else if (bpp == 1) {
                uint32_t p = row_off + (uint32_t)(sx >> 3);
                if (p < (uint32_t)sz) {
                    int bit = (raw[p] >> (7 - (sx & 7))) & 1;
                    lum = bit ? 255 : 0;
                }
            }
            int on = (lum < threshold);
            if (invert) on = !on;
            qs_logo_set_px(out_bmp1024, dx, dy, on);
        }
    }
    free(raw);
    return 0;
}

int qs_logo_save_bmp_file(const char *path, const uint8_t bmp1024[1024]) {
    if (!wup_fs_ok()) return -1;
    const int W = 128, H = 64;
    const int file_sz = 54 + W * H * 3;
    uint8_t hdr[54];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    wr32le(hdr + 2, (uint32_t)file_sz);
    hdr[10] = 54; hdr[14] = 40;
    wr32le(hdr + 18, W); wr32le(hdr + 22, H);
    hdr[26] = 1; hdr[28] = 24;
    if (fs_stream_open(path) != 0) return -1;
    if (fs_stream_write(hdr, 54) != 0) { fs_stream_close(); return -1; }
    uint8_t line[128 * 3];
    for (int y = H - 1; y >= 0; y--) {
        for (int x = 0; x < W; x++) {
            uint8_t v = qs_logo_get_px(bmp1024, x, y) ? 0 : 255;
            line[x * 3 + 0] = v; line[x * 3 + 1] = v; line[x * 3 + 2] = v;
        }
        if (fs_stream_write(line, sizeof(line)) != 0) { fs_stream_close(); return -1; }
    }
    return fs_stream_close();
}

/* ===================== Channels Reader / Quick Editor ===================== */
int qs_cmd_read_channels(qst_t *t, qs_state_t *st, int start_ch, int count, qs_channel_t *out, qs_progress_cb cb, void *ud) {
    if (!t->open || !out || count <= 0) return -1;
    if (t->mode == QST_DEMO) {
        static const struct { uint16_t idx; uint32_t frq, off; uint8_t dir, mod, pwr, bw; const char *name; } DCH[8] = {
            { 0,  14550000u, 0u,      0, 0, 7, 0, "VHF APPEL"  },
            { 1,  14575000u, 60000u,  2, 0, 6, 0, "R6 RELAIS"  },
            { 2,  14480000u, 0u,      0, 0, 5, 0, "APRS EU"    },
            { 3,  43350000u, 0u,      0, 0, 7, 0, "UHF APPEL"  },
            { 4,  43920000u, 940000u, 2, 0, 6, 0, "RU736"      },
            { 5,  44600625u, 0u,      0, 0, 1, 1, "PMR CH01"   },
            { 6,  12150000u, 0u,      0, 1, 1, 0, "AIR URG"    },
            { 7,  2755500u,  0u,      0, 2, 1, 1, "CB 27.555"  },
        };
        for (int i = 0; i < count; i++) {
            int idx = start_ch + i;
            memset(&out[i], 0, sizeof(out[i]));
            out[i].index = (uint16_t)idx;
            out[i].attr_val = 0x0007u;
            for (int k = 0; k < 8; k++) {
                if (DCH[k].idx == idx) {
                    out[i].used       = 1;
                    out[i].freq_rx    = DCH[k].frq;
                    out[i].tx_offset  = DCH[k].off;
                    out[i].offset_dir = DCH[k].dir;
                    out[i].modulation = DCH[k].mod;
                    out[i].power      = DCH[k].pwr;
                    out[i].bandwidth  = DCH[k].bw;
                    out[i].attr_val   = qs_freq_to_band(DCH[k].frq);
                    strcpy(out[i].name, DCH[k].name);
                }
            }
        }
        if (cb) cb(count, count, "Canaux simules charges", ud);
        return 0;
    }
    if (!st->info.valid && qs_cmd_device_info(t, st) != 0) return -1;

    /* 1. Read attributes block (2 bytes per channel at 0x8000) */
    uint8_t *attrs = (uint8_t *)malloc((size_t)(count * 2));
    if (!attrs) return -1;
    if (qs_cmd_read_eeprom(t, st, (uint16_t)(QS_K1_CH_ATTR_BASE + start_ch * 2), attrs, (uint16_t)(count * 2), NULL, NULL) != 0) {
        free(attrs);
        return -1;
    }

    /* 2. Only read frequency & name records for active channels (fast!) */
    for (int i = 0; i < count; i++) {
        uint16_t idx = (uint16_t)(start_ch + i);
        memset(&out[i], 0, sizeof(out[i]));
        out[i].index = idx;
        uint16_t av = rd16le(attrs + i * 2);
        out[i].attr_val = av;
        uint8_t band = (uint8_t)(av & 7u);
        if (av != 0xFFFFu && band != 7u) {
            uint8_t rec[16], nm[16];
            if (qs_cmd_read_eeprom(t, st, (uint16_t)(QS_K1_CH_FREQ_BASE + idx * 16), rec, 16, NULL, NULL) == 0 &&
                qs_cmd_read_eeprom(t, st, (uint16_t)(QS_K1_CH_NAME_BASE + idx * 16), nm, 16, NULL, NULL) == 0) {
                uint32_t frq = rd32le(rec + 0);
                if (frq != 0 && frq != 0xFFFFFFFFu) {
                    out[i].used         = 1;
                    out[i].freq_rx      = frq;
                    out[i].tx_offset    = rd32le(rec + 4);
                    out[i].raw_extra[0] = rec[8];
                    out[i].raw_extra[1] = rec[9];
                    out[i].raw_extra[2] = rec[10];
                    out[i].modulation   = (rec[11] >> 4) & 0x0Fu;
                    out[i].offset_dir   = rec[11] & 0x0Fu;
                    out[i].tx_lock      = (rec[12] >> 6) & 1u;
                    out[i].power        = (rec[12] >> 2) & 7u;
                    out[i].bandwidth    = (rec[12] >> 1) & 1u;
                    out[i].step         = rec[14];
                    int k = 0;
                    for (int j = 0; j < 10; j++) {
                        if (nm[j] == 0 || nm[j] == 0xFF) break;
                        if (nm[j] >= 32 && nm[j] <= 126) out[i].name[k++] = (char)nm[j];
                    }
                    while (k > 0 && out[i].name[k - 1] == ' ') k--;
                    out[i].name[k] = 0;
                }
            }
        }
        if (cb && ((i & 7) == 7 || i == count - 1)) {
            cb(i + 1, count, "Lecture canaux UV-K1...", ud);
        }
    }
    free(attrs);
    return 0;
}

int qs_cmd_write_channel(qst_t *t, qs_state_t *st, const qs_channel_t *ch) {
    if (!t->open || !ch || ch->index >= 1024) return -1;
    if (t->mode == QST_DEMO) return 0;
    if (!st->info.valid && qs_cmd_device_info(t, st) != 0) return -1;

    /* 1. Build 16-byte channel record (settings.c SETTINGS_SaveChannel layout) */
    uint8_t rec[16];
    memset(rec, 0, sizeof(rec));
    wr32le(rec + 0, ch->freq_rx);
    wr32le(rec + 4, ch->tx_offset);
    rec[8]  = ch->raw_extra[0];
    rec[9]  = ch->raw_extra[1];
    rec[10] = ch->raw_extra[2];
    rec[11] = (uint8_t)(((ch->modulation & 0x0Fu) << 4) | (ch->offset_dir & 0x0Fu));
    rec[12] = (uint8_t)(((ch->tx_lock & 1u) << 6) | ((ch->power & 7u) << 2) | ((ch->bandwidth & 1u) << 1));
    rec[13] = 0;
    rec[14] = ch->step;
    rec[15] = 0;

    if (qs_cmd_write_eeprom(t, st, (uint16_t)(QS_K1_CH_FREQ_BASE + ch->index * 16), rec, 16, NULL, NULL) != 0)
        return -1;

    /* 2. Write 16-byte channel name at 0x4000 + index*16 */
    uint8_t nm[16];
    memset(nm, 0, sizeof(nm));
    for (int i = 0; i < 10 && ch->name[i]; i++) nm[i] = (uint8_t)ch->name[i];
    if (qs_cmd_write_eeprom(t, st, (uint16_t)(QS_K1_CH_NAME_BASE + ch->index * 16), nm, 16, NULL, NULL) != 0)
        return -1;

    /* 3. Read-Modify-Write 8-byte aligned attribute chunk at 0x8000 */
    uint16_t attr_off = (uint16_t)(QS_K1_CH_ATTR_BASE + ((ch->index * 2u) & ~7u));
    uint8_t abuf[8];
    if (qs_cmd_read_eeprom(t, st, attr_off, abuf, 8, NULL, NULL) != 0) return -1;
    uint16_t av = (uint16_t)((ch->attr_val & ~7u) | (qs_freq_to_band(ch->freq_rx) & 7u));
    if (ch->attr_val == 0xFFFFu) av = qs_freq_to_band(ch->freq_rx);
    wr16le(abuf + ((ch->index * 2u) & 7u), av);
    return qs_cmd_write_eeprom(t, st, attr_off, abuf, 8, NULL, NULL);
}

int qs_cmd_delete_channel(qst_t *t, qs_state_t *st, uint16_t index) {
    if (!t->open || index >= 1024) return -1;
    if (t->mode == QST_DEMO) return 0;
    if (!st->info.valid && qs_cmd_device_info(t, st) != 0) return -1;

    /* Mark band=7 in 8-byte aligned attribute block and clear name */
    uint16_t attr_off = (uint16_t)(QS_K1_CH_ATTR_BASE + ((index * 2u) & ~7u));
    uint8_t abuf[8];
    if (qs_cmd_read_eeprom(t, st, attr_off, abuf, 8, NULL, NULL) != 0) return -1;
    wr16le(abuf + ((index * 2u) & 7u), 0x0007u);
    if (qs_cmd_write_eeprom(t, st, attr_off, abuf, 8, NULL, NULL) != 0) return -1;

    uint8_t z[16];
    memset(z, 0xFF, sizeof(z));
    qs_cmd_write_eeprom(t, st, (uint16_t)(QS_K1_CH_FREQ_BASE + index * 16), z, 16, NULL, NULL);
    memset(z, 0, sizeof(z));
    return qs_cmd_write_eeprom(t, st, (uint16_t)(QS_K1_CH_NAME_BASE + index * 16), z, 16, NULL, NULL);
}

/* ===================== Overlay Apps Manager & .app Installer ===================== */
static int qs_app_read_slot(qst_t *t, qs_state_t *st, uint8_t slot, uint32_t offset, uint8_t *out, uint16_t len) {
    uint16_t done = 0;
    while (done < len) {
        uint16_t chunk = (uint16_t)((len - done > 128u) ? 128u : (len - done));
        uint8_t req[12];
        req[0] = slot; req[1] = 0;
        wr32le(req + 2, offset + done);
        wr16le(req + 6, chunk);
        wr32le(req + 8, st->session_ts);
        if (qs_send_packet(t, QS_CMD_APP_READ, req, 12) != 0) return -1;
        uint8_t resp[144];
        uint16_t rlen = 0;
        if (qs_wait_reply(t, QS_CMD_APP_READ_RESP, resp, &rlen, sizeof(resp), 1200) != 0) return -1;
        if (rlen < (uint16_t)(8u + chunk) || resp[1] != 0) return -1;
        memcpy(out + done, resp + 8, chunk);
        done += chunk;
    }
    return 0;
}

static int qs_app_write_span(qst_t *t, qs_state_t *st, uint8_t slot, uint32_t base, const uint8_t *data, uint32_t len,
                             uint32_t *done_acc, uint32_t total_all, qs_progress_cb cb, void *ud) {
    uint32_t off = 0;
    while (off < len) {
        uint16_t chunk = (uint16_t)((len - off > 128u) ? 128u : (len - off));
        uint8_t req[12 + 128];
        req[0] = slot; req[1] = 0;
        wr32le(req + 2, base + off);
        wr16le(req + 6, chunk);
        wr32le(req + 8, st->session_ts);
        memcpy(req + 12, data + off, chunk);

        int ok = 0;
        for (int tries = 0; tries < 5 && !ok; tries++) {
            if (qs_send_packet(t, QS_CMD_APP_WRITE, req, (uint16_t)(12u + chunk)) != 0) continue;
            uint8_t resp[8];
            uint16_t rlen = 0;
            if (qs_wait_reply(t, QS_CMD_APP_WRITE_RESP, resp, &rlen, sizeof(resp), 1500) == 0 &&
                rlen >= 2 && resp[1] == 0) {
                ok = 1;
            } else {
                wup_sleep(50);
            }
        }
        if (!ok) return -1;
        off += chunk;
        if (done_acc) *done_acc += chunk;
        if (cb && done_acc && total_all > 0) {
            cb((int)*done_acc, (int)total_all, "Installation .app...", ud);
        }
    }
    return 0;
}

int qs_cmd_scan_apps(qst_t *t, qs_state_t *st, qs_app_slot_t *out, int max_out, qs_progress_cb cb, void *ud) {
    if (!t->open || !out || max_out <= 0) return -1;
    if (t->mode == QST_DEMO) {
        static const struct { const char *name, *ver; uint32_t sz; uint8_t slot; } DEMO_APPS[5] = {
            { "Spectrum",  "v2.4", 3584, 0 },
            { "APRS RX",   "v1.8", 4096, 1 },
            { "FoxHunt",   "v1.2", 2560, 2 },
            { "RF Log",    "v2.0", 3072, 3 },
            { "CW Keyer",  "v1.1", 2048, 4 },
        };
        int n = max_out < 5 ? max_out : 5;
        for (int i = 0; i < n; i++) {
            memset(&out[i], 0, sizeof(out[i]));
            out[i].slot = DEMO_APPS[i].slot;
            out[i].order = (uint8_t)i;
            out[i].valid = 1;
            out[i].hdr_version = 2;
            out[i].api_min = 5;
            out[i].code_size = DEMO_APPS[i].sz;
            strcpy(out[i].name, DEMO_APPS[i].name);
            strcpy(out[i].version, DEMO_APPS[i].ver);
        }
        if (cb) cb(96, 96, "5 apps detectees (Demo)", ud);
        return n;
    }
    if (!st->info.valid && qs_cmd_device_info(t, st) != 0) return -1;

    int found = 0;
    for (int s = 0; s < QS_K1_APP_SLOTS && found < max_out; s++) {
        uint8_t req[2] = { (uint8_t)s, 0 };
        if (qs_send_packet(t, QS_CMD_APP_INFO, req, 1) != 0) break;
        uint8_t resp[80];
        uint16_t rlen = 0;
        if (qs_wait_reply(t, QS_CMD_APP_INFO_RESP, resp, &rlen, sizeof(resp), 250) != 0) {
            if (s == 0) return -1;
            break;
        }
        if (rlen >= 67 && resp[1] == 0) {
            const uint8_t *h = resp + 2;
            if (rd32le(h) == 0x31504146u) {
                qs_app_slot_t *a = &out[found++];
                memset(a, 0, sizeof(*a));
                a->slot        = resp[0];
                a->valid       = 1;
                a->hdr_version = rd16le(h + 4);
                a->api_min     = h[7];
                a->code_size   = rd32le(h + 8);
                a->flags       = rd16le(h + 18);
                memcpy(a->name, h + 20, 16);
                a->name[16] = 0;
                memcpy(a->version, h + 36, 16);
                a->version[16] = 0;
                a->asset_size  = rd16le(h + 60);
                a->order       = resp[66];
            }
        }
        if (cb && ((s & 7) == 7 || s == QS_K1_APP_SLOTS - 1)) {
            cb(s + 1, QS_K1_APP_SLOTS, "Scan slots Apps...", ud);
        }
    }
    return found;
}

int qs_cmd_erase_app_slot(qst_t *t, qs_state_t *st, uint8_t slot) {
    if (!t->open) return -1;
    if (t->mode == QST_DEMO) return 0;
    if (!st->info.valid && qs_cmd_device_info(t, st) != 0) return -1;
    uint8_t req[6];
    req[0] = slot;
    req[1] = 1;
    wr32le(req + 2, st->session_ts);
    if (qs_send_packet(t, QS_CMD_APP_ERASE, req, 6) != 0) return -1;
    uint8_t resp[8];
    uint16_t rlen = 0;
    if (qs_wait_reply(t, QS_CMD_APP_ERASE_RESP, resp, &rlen, sizeof(resp), 2500) != 0) return -1;
    return (rlen >= 2 && resp[1] == 0) ? 0 : -1;
}

/* Exact implementation of App/apps/install_app.py (pooled 192-page allocator, 0x073x + 0x0760) */
int qs_cmd_install_app_blob(qst_t *t, qs_state_t *st, const uint8_t *blob, uint32_t len, int *out_slot,
                            qs_progress_cb cb, void *ud, char *err, int err_cap) {
    if (!blob || len < 64 || rd32le(blob) != 0x31504146u) {
        snprintf(err, (size_t)err_cap, "Fichier .app invalide (header FAP1 absent)");
        return -1;
    }
    if (rd16le(blob + 4) != 2u) {
        snprintf(err, (size_t)err_cap, "Version header .app non supportee (v2 requis)");
        return -1;
    }
    uint32_t code_size  = rd32le(blob + 8);
    uint16_t flags      = rd16le(blob + 18);
    uint16_t asset_size = rd16le(blob + 60);
    if (code_size == 0 || 64u + code_size + asset_size != len) {
        snprintf(err, (size_t)err_cap, "Tailles code/assets incoherentes");
        return -1;
    }
    if (!t->open) { snprintf(err, (size_t)err_cap, "Connexion non ouverte"); return -1; }
    if (t->mode == QST_DEMO) {
        if (cb) cb((int)len, (int)len, "Installation .app simulee OK", ud);
        if (out_slot) *out_slot = 5;
        return 0;
    }
    if (!st->info.valid && qs_cmd_device_info(t, st) != 0) {
        snprintf(err, (size_t)err_cap, "Handshake 0x0514 impossible");
        return -1;
    }

    /* 1. Scan all 96 slots & read valid page maps to build occupancy bitmap */
    uint8_t taken[QS_K1_APP_POOL_PAGES];
    memset(taken, 0, sizeof(taken));
    int target_slot = -1;
    uint16_t old_pages[QS_K1_APP_MAP_MAX];
    int old_page_n = 0;

    for (int s = 0; s < QS_K1_APP_SLOTS; s++) {
        uint8_t req[2] = { (uint8_t)s, 0 };
        if (qs_send_packet(t, QS_CMD_APP_INFO, req, 1) != 0) continue;
        uint8_t resp[80];
        uint16_t rlen = 0;
        if (qs_wait_reply(t, QS_CMD_APP_INFO_RESP, resp, &rlen, sizeof(resp), 250) != 0) {
            if (s == 0) { snprintf(err, (size_t)err_cap, "Firmware sans support Apps"); return -1; }
            break;
        }
        if (rlen >= 66 && rd32le(resp + 2) == 0x31504146u && rd16le(resp + 6) == 2u) {
            taken[s] = 1;
            int is_same = (memcmp(resp + 22, blob + 20, 16) == 0);
            uint8_t map_raw[4 + 2 * QS_K1_APP_MAP_MAX];
            if (qs_app_read_slot(t, st, (uint8_t)s, QS_K1_APP_MAP_OFFSET, map_raw, sizeof(map_raw)) == 0) {
                uint16_t mcrc = rd16le(map_raw);
                uint8_t  mcnt = map_raw[2];
                if (mcnt <= QS_K1_APP_MAP_MAX &&
                    (qs_crc32(map_raw + 2, 2 + 2 * mcnt) & 0xFFFFu) == mcrc) {
                    for (int k = 0; k < mcnt; k++) {
                        uint16_t pg = rd16le(map_raw + 4 + 2 * k);
                        if (pg < QS_K1_APP_POOL_PAGES) {
                            taken[pg] = 1;
                            if (is_same && old_page_n < QS_K1_APP_MAP_MAX) old_pages[old_page_n++] = pg;
                        }
                    }
                }
            }
            if (is_same && target_slot < 0) target_slot = s;
        }
        if (cb && ((s & 15) == 15)) cb(s + 1, QS_K1_APP_SLOTS, "Analyse pool 192 pages...", ud);
    }

    if (target_slot >= 0) {
        /* Updating existing app: its previous pages become free again */
        for (int k = 0; k < old_page_n; k++) taken[old_pages[k]] = 0;
    } else {
        for (int s = 0; s < QS_K1_APP_SLOTS; s++) {
            if (!taken[s]) { target_slot = s; break; }
        }
    }
    if (target_slot < 0) {
        snprintf(err, (size_t)err_cap, "Plus aucun slot libre (96/96)");
        return -1;
    }
    taken[target_slot] = 1;

    /* 2. Compute required sectors: code + extra assets + log sectors */
    uint32_t n_code  = (code_size + 4095u) / 4096u;
    uint32_t extra_a = (asset_size > QS_K1_APP_ASSET_MAX) ? (asset_size - QS_K1_APP_ASSET_MAX) : 0u;
    uint32_t n_asset = (extra_a + 4095u) / 4096u;
    uint32_t n_log   = (flags & 0x00F0u) >> 4;
    uint32_t need    = n_code + n_asset + n_log;
    if (need > QS_K1_APP_MAP_MAX) {
        snprintf(err, (size_t)err_cap, "App trop grande (%u pages > 64)", (unsigned)need);
        return -1;
    }

    /* Allocate pages: 96..191 first, then 95..0 downward */
    uint16_t pages[QS_K1_APP_MAP_MAX];
    uint32_t got = 0;
    for (int p = QS_K1_APP_SLOTS; p < QS_K1_APP_POOL_PAGES && got < need; p++) {
        if (!taken[p]) { pages[got++] = (uint16_t)p; taken[p] = 1; }
    }
    for (int p = QS_K1_APP_SLOTS - 1; p >= 0 && got < need; p--) {
        if (!taken[p]) { pages[got++] = (uint16_t)p; taken[p] = 1; }
    }
    if (got < need) {
        snprintf(err, (size_t)err_cap, "Espace Flash insuffisant (%u/%u pages)", (unsigned)got, (unsigned)need);
        return -1;
    }

    /* 3. Erase header page (flag=0 keeps per-app config) */
    if (cb) cb(0, (int)len, "Effacement slot header...", ud);
    {
        uint8_t req[6] = { (uint8_t)target_slot, 0, 0, 0, 0, 0 };
        wr32le(req + 2, st->session_ts);
        uint8_t resp[8]; uint16_t rlen = 0;
        if (qs_send_packet(t, QS_CMD_APP_ERASE, req, 6) != 0 ||
            qs_wait_reply(t, QS_CMD_APP_ERASE_RESP, resp, &rlen, sizeof(resp), 4000) != 0 || resp[1] != 0) {
            snprintf(err, (size_t)err_cap, "Echec effacement slot %d", target_slot);
            return -1;
        }
    }

    /* 4. Write page map at 0x064 and erase listed pages (flag=2) */
    uint8_t map_buf[4 + 2 * QS_K1_APP_MAP_MAX];
    map_buf[2] = (uint8_t)need;
    map_buf[3] = 0;
    for (uint32_t i = 0; i < need; i++) wr16le(map_buf + 4 + i * 2, pages[i]);
    wr16le(map_buf, (uint16_t)(qs_crc32(map_buf + 2, (int)(2 + need * 2)) & 0xFFFFu));

    if (qs_app_write_span(t, st, (uint8_t)target_slot, QS_K1_APP_MAP_OFFSET, map_buf, 4u + need * 2u, NULL, 0, NULL, NULL) != 0) {
        snprintf(err, (size_t)err_cap, "Echec ecriture page map");
        return -1;
    }
    if (cb) cb(0, (int)len, "Effacement pages allouees...", ud);
    {
        uint8_t req[6] = { (uint8_t)target_slot, 2, 0, 0, 0, 0 };
        wr32le(req + 2, st->session_ts);
        uint8_t resp[8]; uint16_t rlen = 0;
        if (qs_send_packet(t, QS_CMD_APP_ERASE, req, 6) != 0 ||
            qs_wait_reply(t, QS_CMD_APP_ERASE_RESP, resp, &rlen, sizeof(resp), 15000) != 0 || resp[1] != 0) {
            snprintf(err, (size_t)err_cap, "Echec effacement pages (firmware Fusion v7+ requis)");
            return -1;
        }
    }

    /* 5. Write code, head assets, tail assets, and 64-byte header LAST */
    const uint8_t *code   = blob + 64;
    const uint8_t *assets = blob + 64 + code_size;
    uint32_t head_a = asset_size <= QS_K1_APP_ASSET_MAX ? asset_size : QS_K1_APP_ASSET_MAX;
    uint32_t tail_a = asset_size > QS_K1_APP_ASSET_MAX ? (asset_size - QS_K1_APP_ASSET_MAX) : 0u;
    uint32_t done_acc = 0, total_all = code_size + asset_size + 64u;

    if (qs_app_write_span(t, st, (uint8_t)target_slot, QS_K1_APP_CODE_OFFSET, code, code_size, &done_acc, total_all, cb, ud) != 0 ||
        (head_a > 0 && qs_app_write_span(t, st, (uint8_t)target_slot, QS_K1_APP_ASSET_OFFSET, assets, head_a, &done_acc, total_all, cb, ud) != 0) ||
        (tail_a > 0 && qs_app_write_span(t, st, (uint8_t)target_slot, (1u + n_code) * 4096u, assets + head_a, tail_a, &done_acc, total_all, cb, ud) != 0) ||
        qs_app_write_span(t, st, (uint8_t)target_slot, 0, blob, 64, &done_acc, total_all, cb, ud) != 0) {
        snprintf(err, (size_t)err_cap, "Echec ecriture donnees .app");
        return -1;
    }

    /* 6. Validate slot (0x0736 -> 0x0737) */
    uint8_t vreq[2] = { (uint8_t)target_slot, 0 };
    uint8_t vresp[8]; uint16_t vrlen = 0;
    if (qs_send_packet(t, QS_CMD_APP_VALIDATE, vreq, 1) != 0 ||
        qs_wait_reply(t, QS_CMD_APP_VALIDATE_ACK, vresp, &vrlen, sizeof(vresp), 8000) != 0 || vresp[1] != 0) {
        snprintf(err, (size_t)err_cap, "Validation slot %d refusee (code %u)", target_slot, vrlen >= 2 ? vresp[1] : 255);
        return -1;
    }
    if (out_slot) *out_slot = target_slot;
    return 0;
}

/* ===================== UV-K1 Factory Bootloader Flasher (Plain + FWAT/FWA1) ===================== */
#define FWAT_MAGIC 0x54415746u /* "FWAT" */
#define FWA1_MAGIC 0x31415746u /* "FWA1" */

/* Split optional F4HWN v7/v8 FWAT trailer into image + FWA1 asset pack (js/firmware-package.js) */
static int split_fwat_package(const uint8_t *raw, uint32_t len,
                              const uint8_t **out_img, uint32_t *out_img_len,
                              const uint8_t **out_pack, uint32_t *out_pack_len,
                              char *err, int err_cap) {
    *out_img = raw; *out_img_len = len;
    *out_pack = NULL; *out_pack_len = 0;
    if (len < 16) return 0;
    uint32_t tail = len - 16u;
    if (rd32le(raw + tail) != FWAT_MAGIC) return 0; /* plain binary */

    uint32_t img_sz  = rd32le(raw + tail + 4);
    uint32_t pack_sz = rd32le(raw + tail + 8);
    uint32_t exp_crc = rd32le(raw + tail + 12);
    if (img_sz == 0 || pack_sz < 32 || img_sz + pack_sz != tail || pack_sz > 0x4000u) {
        snprintf(err, (size_t)err_cap, "Conteneur FWAT invalide");
        return -1;
    }
    if (qs_crc32(raw, (int)tail) != exp_crc) {
        snprintf(err, (size_t)err_cap, "CRC-32 du pack FWAT invalide");
        return -1;
    }
    const uint8_t *pack = raw + img_sz;
    if (rd32le(pack) != FWA1_MAGIC || rd16le(pack + 4) != 1u || rd16le(pack + 6) != 32u) {
        snprintf(err, (size_t)err_cap, "Header d'assets FWA1 invalide");
        return -1;
    }
    uint32_t pl_sz = rd32le(pack + 8);
    if (32u + pl_sz != pack_sz || qs_crc32(pack + 32, (int)pl_sz) != rd32le(pack + 12)) {
        snprintf(err, (size_t)err_cap, "CRC-32 des assets FWA1 invalide");
        return -1;
    }
    *out_img = raw; *out_img_len = img_sz;
    *out_pack = pack; *out_pack_len = pack_sz;
    return 0;
}

static int upload_fw_assets(qst_t *t, qs_state_t *st, const uint8_t *pack, uint32_t pack_len,
                            int post_flash_wait, qs_progress_cb cb, void *ud, char *err, int err_cap) {
    /* First boot of F4HWN v7/v8 backs up the newly flashed firmware to external SPI flash
       before starting normal UART/USB VCP (can take 5..15s, and USB-C re-enumerates).
       Auto-reconnect Wi-Fi TCP if the bridge dropped or radio went silent (raises DTR). */
    int max_wait_s = post_flash_wait ? 45 : 10;
    uint32_t t0 = wup_us();
    int ready = 0, silent_probes = 0;
    if (post_flash_wait) {
        if (cb) cb(0, (int)pack_len, "Redemarrage UV-K1 (attente FWA1)...", ud);
        wup_sleep(1200); /* let bootloader finish reset before probing */
    }

    while (!ready) {
        int elapsed_s = (int)((wup_us() - t0) / 1000000u);
        if (elapsed_s >= max_wait_s) break;
        if (wup_buttons() & WUP_B) {
            snprintf(err, (size_t)err_cap, "Envoi assets FWA1 annule (bouton B)");
            return -1;
        }
        if (cb) {
            char m[64];
            snprintf(m, sizeof(m), "Attente UV-K1 pour assets FWA1 (%ds/%ds)...", elapsed_s, max_wait_s);
            cb(0, (int)pack_len, m, ud);
        }
        if (!t->open) {
            if (qst_open(t, t->mode, t->host, t->port, t->baud) != 0) {
                wup_sleep(450);
                continue;
            }
            silent_probes = 0;
            wup_sleep(150);
        }
        if (qs_cmd_device_info(t, st) == 0) {
            ready = 1;
            break;
        }
        silent_probes++;
        /* Cycle TCP link every 4 silent probes so bridge reopens serial & raises DTR */
        if (t->mode == QST_WIFI && silent_probes >= 4) {
            qst_close(t);
            silent_probes = 0;
            wup_sleep(400);
        } else {
            wup_sleep(300);
        }
    }
    if (!ready) {
        snprintf(err, (size_t)err_cap, "Radio muette apres reboot — utilisez [Assets FWA1]");
        return -1;
    }

    /* 1. Query asset info (0x0750, slot=0xFF) to resolve running slot & verify buildId */
    uint8_t slot = 0xFF;
    uint8_t resp[80]; uint16_t rlen = 0;
    {
        uint8_t ireq[2] = { 0xFF, 0 };
        if (qs_send_packet(t, QS_CMD_ASSET_INFO, ireq, 1) != 0 ||
            qs_wait_reply(t, QS_CMD_ASSET_INFO_RESP, resp, &rlen, sizeof(resp), 3000) != 0 || rlen < 4) {
            snprintf(err, (size_t)err_cap, "Firmware sans support assets FWA1 (0x0750)");
            return -1;
        }
        slot = resp[0];
        uint8_t running_slot = resp[2];
        if (slot == running_slot && rlen >= 52 && memcmp(resp + 36, pack + 16, 16) != 0) {
            snprintf(err, (size_t)err_cap, "Assets FWA1 incompatibles avec le firmware actif");
            return -1;
        }
    }

    /* 2. Erase running slot asset zone (0x0752, up to 30s timeout like flash.js) */
    if (cb) cb(0, (int)pack_len, "Effacement zone assets FWA1 (16 Ko)...", ud);
    {
        uint8_t ereq[6] = { slot, 0, 0, 0, 0, 0 };
        wr32le(ereq + 2, st->session_ts);
        if (qs_send_packet(t, QS_CMD_ASSET_ERASE, ereq, 6) != 0 ||
            qs_wait_reply(t, QS_CMD_ASSET_ERASE_RESP, resp, &rlen, sizeof(resp), 30000) != 0 || rlen < 2 || resp[1] != 0) {
            snprintf(err, (size_t)err_cap, "Echec effacement zone assets (0x0752, st=%u)", rlen >= 2 ? resp[1] : 255);
            return -1;
        }
    }

    /* 3. Write PAYLOAD FIRST (offset 32..pack_len) in 128-byte chunks, then 32-byte HEADER LAST!
          Matches flash.js writeFirmwareAssets so an interrupted upload never validates. */
    uint32_t off = 32u;
    while (off < pack_len) {
        uint16_t chunk = (uint16_t)((pack_len - off > 128u) ? 128u : (pack_len - off));
        uint8_t wreq[12 + 128];
        wreq[0] = slot; wreq[1] = 0;
        wr32le(wreq + 2, off);
        wr16le(wreq + 6, chunk);
        wr32le(wreq + 8, st->session_ts);
        memcpy(wreq + 12, pack + off, chunk);
        int ok = 0;
        for (int tr = 0; tr < 5 && !ok; tr++) {
            if (qs_send_packet(t, QS_CMD_ASSET_WRITE, wreq, (uint16_t)(12u + chunk)) != 0) { wup_sleep(60); continue; }
            if (qs_wait_reply(t, QS_CMD_ASSET_WRITE_RESP, resp, &rlen, sizeof(resp), 1500) == 0 && rlen >= 2 && resp[1] == 0)
                ok = 1;
            else
                wup_sleep(60);
        }
        if (!ok) {
            snprintf(err, (size_t)err_cap, "Echec ecriture assets FWA1 +0x%X", (unsigned)off);
            return -1;
        }
        off += chunk;
        if (cb) cb((int)off, (int)pack_len, "Envoi assets FWA1 (polices/menus)...", ud);
    }

    /* 4. Write 32-byte FWA1 header at offset 0 LAST */
    {
        uint8_t wreq[12 + 32];
        wreq[0] = slot; wreq[1] = 0;
        wr32le(wreq + 2, 0u);
        wr16le(wreq + 6, 32u);
        wr32le(wreq + 8, st->session_ts);
        memcpy(wreq + 12, pack, 32);
        int ok = 0;
        for (int tr = 0; tr < 5 && !ok; tr++) {
            if (qs_send_packet(t, QS_CMD_ASSET_WRITE, wreq, 12u + 32u) != 0) { wup_sleep(60); continue; }
            if (qs_wait_reply(t, QS_CMD_ASSET_WRITE_RESP, resp, &rlen, sizeof(resp), 1500) == 0 && rlen >= 2 && resp[1] == 0)
                ok = 1;
            else
                wup_sleep(60);
        }
        if (!ok) {
            snprintf(err, (size_t)err_cap, "Echec ecriture header FWA1");
            return -1;
        }
    }

    /* 5. Validate & trigger live reload/redraw on running firmware (0x0756) */
    if (cb) cb((int)pack_len, (int)pack_len, "Validation assets FWA1...", ud);
    {
        uint8_t vreq[2] = { slot, 0 };
        if (qs_send_packet(t, QS_CMD_ASSET_VALID, vreq, 1) != 0 ||
            qs_wait_reply(t, QS_CMD_ASSET_VALID_RESP, resp, &rlen, sizeof(resp), 8000) != 0 || rlen < 2 || resp[1] != 0) {
            snprintf(err, (size_t)err_cap, "Validation assets FWA1 refusee (code %u)", rlen >= 2 ? resp[1] : 255);
            return -1;
        }
    }
    return 0;
}

int qs_install_k1_assets(qst_t *t, qs_state_t *st, const uint8_t *fw, uint32_t len, qs_progress_cb cb, void *ud, char *err, int err_cap) {
    const uint8_t *img = NULL, *pack = NULL;
    uint32_t img_len = 0, pack_len = 0;
    if (split_fwat_package(fw, len, &img, &img_len, &pack, &pack_len, err, err_cap) != 0) return -1;
    if (!pack || pack_len == 0) {
        snprintf(err, (size_t)err_cap, "Ce firmware ne contient pas d'assets FWA1");
        return -1;
    }
    if (t->mode == QST_DEMO) {
        if (cb) cb((int)pack_len, (int)pack_len, "Simulation assets FWA1 OK", ud);
        return 0;
    }
    return upload_fw_assets(t, st, pack, pack_len, 0, cb, ud, err, err_cap);
}

int qs_validate_k1_firmware(const uint8_t *fw, uint32_t len, char *err, int err_cap) {
    const uint8_t *img = NULL, *pack = NULL;
    uint32_t img_len = 0, pack_len = 0;
    if (split_fwat_package(fw, len, &img, &img_len, &pack, &pack_len, err, err_cap) != 0) return -1;

    uint32_t max_sz = QS_K1_FLASH_END - QS_K1_APP_BASE;
    if (!img || img_len < 256) {
        snprintf(err, (size_t)err_cap, "Fichier firmware trop court (< 256 o)");
        return -1;
    }
    if (img_len > max_sz) {
        snprintf(err, (size_t)err_cap, "Image FW trop grande (%u > %u o)", (unsigned)img_len, (unsigned)max_sz);
        return -1;
    }
    uint32_t msp   = rd32le(img + 0);
    uint32_t reset = rd32le(img + 4);
    uint32_t raddr = reset & ~1u;
    if ((msp & 0x2FFC0000u) != 0x20000000u) {
        snprintf(err, (size_t)err_cap, "MSP invalide (0x%08X) : pas un firmware PY32", (unsigned)msp);
        return -1;
    }
    if (!(reset & 1u) || raddr < QS_K1_APP_BASE || raddr >= QS_K1_FLASH_END) {
        snprintf(err, (size_t)err_cap, "Reset vector hors zone UV-K1 (0x%08X)", (unsigned)reset);
        return -1;
    }
    return 0;
}

int qs_flash_k1_firmware(qst_t *t, qs_state_t *st, const uint8_t *fw, uint32_t len, qs_progress_cb cb, void *ud, char *err, int err_cap) {
    if (qs_validate_k1_firmware(fw, len, err, err_cap) != 0) return -1;
    const uint8_t *img = NULL, *pack = NULL;
    uint32_t img_len = 0, pack_len = 0;
    split_fwat_package(fw, len, &img, &img_len, &pack, &pack_len, err, err_cap);

    if (!t->open) {
        snprintf(err, (size_t)err_cap, "Connexion non ouverte");
        return -1;
    }
    if (t->mode == QST_DEMO) {
        int pages = (int)((img_len + 255u) / 256u);
        for (int p = 0; p <= pages; p += 16) {
            if (cb) cb(p > pages ? pages : p, pages, "Simulation flash UV-K1...", ud);
            wup_sleep(30);
        }
        return 0;
    }

    qst_flush_rx(t);
    uint8_t buf[1024];
    int blen = 0, beacons = 0;
    char bl_ver[20] = { 0 };
    uint32_t t0 = wup_us();
    if (cb) cb(0, 100, "Attente Bootloader (PTT + Power)...", ud);

    while (beacons < 5 && (int)((wup_us() - t0) / 1000u) < 12000) {
        int n = qst_read(t, buf + blen, (int)sizeof(buf) - blen, 20);
        if (n < 0) { snprintf(err, (size_t)err_cap, "Connexion interrompue"); return -1; }
        if (n > 0) blen += n;
        uint16_t mtype = 0, dlen = 0;
        uint8_t data[64];
        while (qs_pop_packet(buf, &blen, &mtype, data, &dlen, sizeof(data)) > 0) {
            if (mtype == QS_CMD_BL_BEACON && dlen >= 20) {
                beacons++;
                memset(bl_ver, 0, sizeof(bl_ver));
                for (int i = 0; i < 16 && (16 + i) < dlen && data[16 + i]; i++) bl_ver[i] = (char)data[16 + i];
            }
        }
    }
    if (beacons < 5) {
        snprintf(err, (size_t)err_cap, "Bootloader non detecte (maintenir PTT + Power)");
        return -1;
    }
    if (bl_ver[0] != '7') {
        snprintf(err, (size_t)err_cap, "Bootloader incompatible: '%s' (7.xx requis)", bl_ver);
        return -1;
    }

    /* Handshake 0x0530 synced to incoming 0x0518 beacons (matches flash.js performHandshake) */
    if (cb) cb(2, 100, "Handshake Bootloader 0x0530...", ud);
    uint8_t hs[4] = { 0, 0, 0, 0 };
    for (int i = 0; i < 4 && bl_ver[i]; i++) hs[i] = (uint8_t)bl_ver[i];
    int hs_sent = 0;
    uint32_t hs_t0 = wup_us();
    while (hs_sent < 3 && (int)((wup_us() - hs_t0) / 1000u) < 2500) {
        int n = qst_read(t, buf + blen, (int)sizeof(buf) - blen, 25);
        if (n < 0) { snprintf(err, (size_t)err_cap, "Connexion interrompue"); return -1; }
        if (n > 0) blen += n;
        uint16_t mtype = 0, dlen = 0;
        uint8_t data[64];
        while (qs_pop_packet(buf, &blen, &mtype, data, &dlen, sizeof(data)) > 0) {
            if (mtype == QS_CMD_BL_BEACON && hs_sent < 3) {
                qs_send_packet(t, QS_CMD_BL_UNLOCK, hs, 4);
                hs_sent++;
                wup_sleep(40);
            }
        }
    }
    while (hs_sent < 3) {
        qs_send_packet(t, QS_CMD_BL_UNLOCK, hs, 4);
        hs_sent++;
        wup_sleep(50);
    }
    wup_sleep(200);
    qst_flush_rx(t);
    blen = 0;

    /* Program 256-byte pages with clean beacon/mismatched-page filtering */
    uint16_t page_count = (uint16_t)((img_len + 255u) / 256u);
    uint32_t ts = wup_us() ^ 0xA55A3311u;
    for (uint16_t page = 0; page < page_count; page++) {
        uint8_t req[268];
        memset(req, 0xFF, sizeof(req));
        wr32le(req + 0, ts);
        wr16le(req + 4, page);
        wr16le(req + 6, page_count);
        wr32le(req + 8, 0);
        uint32_t off = (uint32_t)page * 256u;
        uint32_t cpy = (img_len - off >= 256u) ? 256u : (img_len - off);
        memcpy(req + 12, img + off, cpy);

        int ok = 0;
        for (int tries = 0; tries < 4 && !ok; tries++) {
            if (qs_send_packet(t, QS_CMD_BL_PROG_FW, req, 268) != 0) continue;
            uint32_t pt0 = wup_us();
            while ((int)((wup_us() - pt0) / 1000u) < 3000) {
                if (blen < (int)sizeof(buf)) {
                    int n = qst_read(t, buf + blen, (int)sizeof(buf) - blen, 10);
                    if (n < 0) { snprintf(err, (size_t)err_cap, "Connexion perdue page %u", (unsigned)(page + 1)); return -1; }
                    if (n > 0) blen += n;
                }
                uint16_t rtype = 0, rlen = 0;
                uint8_t resp[32];
                int got_err = 0;
                while (qs_pop_packet(buf, &blen, &rtype, resp, &rlen, sizeof(resp)) > 0) {
                    if (rtype == QS_CMD_BL_BEACON) continue;
                    if (rtype == QS_CMD_BL_PROG_ACK && rlen >= 8) {
                        uint16_t rpage = rd16le(resp + 4);
                        uint16_t rerr  = rd16le(resp + 6);
                        if (rpage != page) continue;
                        if (rerr == 0) { ok = 1; break; }
                        got_err = 1;
                        break;
                    }
                }
                if (ok || got_err) break;
            }
        }
        if (!ok) {
            snprintf(err, (size_t)err_cap, "Echec ecriture page %u/%u", (unsigned)(page + 1), (unsigned)page_count);
            return -1;
        }
        if (cb) {
            char msg[48];
            snprintf(msg, sizeof(msg), "Flash page %u / %u...", (unsigned)(page + 1), (unsigned)page_count);
            cb((int)(page + 1), (int)page_count, msg, ud);
        }
    }

    /* If this is a v7/v8 FWAT package with an FWA1 asset pack, wait for reboot & upload assets! */
    if (pack && pack_len > 0 && st) {
        if (upload_fw_assets(t, st, pack, pack_len, 1, cb, ud, err, err_cap) != 0) return -1;
    }
    return 0;
}
