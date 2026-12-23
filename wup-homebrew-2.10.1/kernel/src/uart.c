/* UART1 on the battery-cover header (README: Installing on a GamePad), 115200 8N1: the kernel log and the shell (shell.c).
 * The register setup is an earlier homebrew library's, which logged from the pad this way. Registers (+0xF0004C40, the UART flasher's
 * regs.h, the boot ROM's loader at ROM 0x3c4): +0x00 received byte, +0x04 byte to send, +0x1C status (bit 0 a byte
 * waiting, bit 1 overrun, bit 5 room to send). Every wait has a limit: nothing hangs without a cable.
 *
 * Receiving: the main loop takes ~34 ms a frame, ~400 bytes at 115200, more than the UART's FIFO holds; the 1 kHz
 * timer tick (irq.c) empties it into a 64 KB ring instead (at most ~12 bytes arrive per tick). In the emulator: UART_LOG=1
 * for the log, --uart-pty for both directions. */
#include "os.h"

#define U(o)  REG(0xf0004c40u + (o))
#define RXN   65536u

static u8 rx[RXN];
static volatile u32 rx_w;
static u32 rx_r;
volatile u32 uart_overruns, uart_lost;
static int uart_raw_mode;

static void uart_set_baud(u32 baud) {
    /* 32 MHz / 8 = 4 MHz clock; oversampling 16 -> 250,000 Hz base.
       num / 625 = baud / 250000 => num = baud / 400 (exact for 9600, 19200, 38400, 57600, 115200). */
    u32 num = (baud * 625u + 125000u) / 250000u;
    if (num < 1) num = 1;
    if (num > 624) num = 624;
    U(0x30) = 0;
    U(0x30) = 1;
    U(0x24) = 1; U(0x28) = num; U(0x2c) = 625;
    U(0x10) = 6;                                                            /* clear RX/TX FIFOs */
    U(0x14) = 3; U(0x18) = 0; U(0x08) = 0;                                  /* 8N1, no interrupts */
}

void uart_init(void) {
    REG(0xf00050d4u) = 0x8001; REG(0xf00050d8u) = 0x0801;                   /* pins: UART1 TX / RX */
    REG(0xf0000058u) |= 1u << 8; REG(0xf0000044u) = 8 - 1; REG(0xf0000058u) &= ~(1u << 8);   /* reset; 32 MHz / 8 */
    uart_set_baud(115200);
    uart_raw_mode = 0;
}
static void uputc(char c) {
    for (int i = 0; i < 100000 && !(U(0x1c) & 0x20); i++) ;
    U(0x04) = (u8)c;
}
void uart_write(const void *p, u32 n) { const u8 *s = p; while (n--) uputc((char)*s++); }
void klog(const char *f, ...) {
    if (uart_raw_mode) return;                                              /* never corrupt binary serial sessions */
    char b[256];
    va_list ap; __builtin_va_start(ap, f);
    vsnprintf(b, sizeof b, f, ap);
    __builtin_va_end(ap);
    for (const char *s = b; *s; s++) { if (*s == '\n') uputc('\r'); uputc(*s); }
}

void uart_rx_poll(void) {                        /* (the 1 kHz tick) */
    for (int i = 0; i < 64; i++) {
        u32 st = U(0x1c);
        if (!(st & 1)) break;
        if (st & 2) uart_overruns++;
        u8 b = (u8)U(0x00);
        if (rx_w - rx_r < RXN) { rx[rx_w % RXN] = b; rx_w++; } else uart_lost++;
    }
}
/* the next received byte, or -1 after `timeout_us` (0: don't wait) */
int uart_getc(u32 timeout_us) {
    for (u32 t = time_us(); rx_w == rx_r; ) if (time_us() - t >= timeout_us) return -1;
    int c = rx[rx_r % RXN];
    rx_r++;
    return c;
}

/* Raw binary UART1 API for apps (e.g. Quansheng UV-K1 at 38400 8N1) */
int uart_raw_open(u32 baud) {
    if (baud < 1200 || baud > 230400) return -1;
    uart_raw_mode = 1;
    uart_set_baud(baud);
    rx_r = rx_w;
    uart_overruns = 0;
    uart_lost = 0;
    return 0;
}

int uart_raw_write(const u8 *p, int n) {
    if (!uart_raw_mode || !p || n < 0) return -1;
    uart_write(p, (u32)n);
    return n;
}

int uart_raw_read(u8 *p, int max, int ms) {
    if (!uart_raw_mode || !p || max <= 0) return -1;
    u32 t0 = ticks_ms;
    while (rx_r == rx_w) {
        uart_rx_poll();
        if (rx_r != rx_w) break;
        if (ms <= 0 || (int)(ticks_ms - t0) >= ms) return 0;
        sched_sleep(1);
    }
    int got = 0;
    while (got < max && rx_r != rx_w) {
        p[got++] = rx[rx_r % RXN];
        rx_r++;
    }
    return got;
}

void uart_raw_close(void) {
    if (!uart_raw_mode) return;
    uart_set_baud(115200);
    rx_r = rx_w;
    uart_raw_mode = 0;
}
