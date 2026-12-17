#include <stdarg.h>
#include "header/driver/serial.h"
#include "header/cpu/portio.h"

// 16550 UART register offsets from the base port
#define UART_DATA          0 // data (DLAB=0) / divisor low byte (DLAB=1)
#define UART_INT_ENABLE    1 // interrupt enable (DLAB=0) / divisor high byte (DLAB=1)
#define UART_FIFO_CONTROL  2
#define UART_LINE_CONTROL  3
#define UART_MODEM_CONTROL 4
#define UART_LINE_STATUS   5

#define UART_LINE_STATUS_TX_EMPTY 0x20

static bool serial_ready = false;

void serial_init(void) {
    uint16_t base = SERIAL_COM1_PORT;
    out(base + UART_INT_ENABLE, 0x00);    // no UART interrupts, we only poll
    out(base + UART_LINE_CONTROL, 0x80);  // DLAB on to set the baud divisor
    out(base + UART_DATA, 0x01);          // divisor 1 -> 115200 baud
    out(base + UART_INT_ENABLE, 0x00);
    out(base + UART_LINE_CONTROL, 0x03);  // 8 data bits, no parity, 1 stop bit
    out(base + UART_FIFO_CONTROL, 0xC7);  // enable + clear FIFOs, 14 byte threshold
    out(base + UART_MODEM_CONTROL, 0x0B); // DTR, RTS, OUT2

    // Loopback self-test: what we send must come back
    out(base + UART_MODEM_CONTROL, 0x1E);
    out(base + UART_DATA, 0xAE);
    if (in(base + UART_DATA) != 0xAE) {
        return; // no (working) serial port
    }
    out(base + UART_MODEM_CONTROL, 0x0F); // normal operation
    serial_ready = true;
}

bool serial_is_ready(void) {
    return serial_ready;
}

static void serial_write_raw(char c) {
    // Bounded wait so a stuck UART can never hang the kernel
    for (int i = 0; i < 100000; i++) {
        if (in(SERIAL_COM1_PORT + UART_LINE_STATUS) & UART_LINE_STATUS_TX_EMPTY) break;
    }
    out(SERIAL_COM1_PORT + UART_DATA, (uint8_t) c);
}

void serial_putchar(char c) {
    if (!serial_ready) return;
    if (c == '\n') serial_write_raw('\r');
    serial_write_raw(c);
}

void serial_puts(const char *str) {
    while (*str) serial_putchar(*str++);
}

static void serial_put_unsigned(uint32_t value, uint32_t base, int min_digits) {
    char buf[12];
    int i = 0;
    do {
        buf[i++] = "0123456789abcdef"[value % base];
        value /= base;
    } while (value > 0 || i < min_digits);
    while (i > 0) serial_putchar(buf[--i]);
}

void klog(const char *fmt, ...) {
    if (!serial_ready) return;
    va_list args;
    va_start(args, fmt);

    serial_puts("[tapOS] ");
    for (const char *p = fmt; *p; p++) {
        if (*p != '%') {
            serial_putchar(*p);
            continue;
        }
        switch (*++p) {
            case 's': {
                const char *s = va_arg(args, const char*);
                serial_puts(s ? s : "(null)");
                break;
            }
            case 'c': serial_putchar((char) va_arg(args, int)); break;
            case 'd': {
                int32_t v = va_arg(args, int32_t);
                if (v < 0) { serial_putchar('-'); v = -v; }
                serial_put_unsigned((uint32_t) v, 10, 1);
                break;
            }
            case 'u': serial_put_unsigned(va_arg(args, uint32_t), 10, 1); break;
            case 'x': serial_put_unsigned(va_arg(args, uint32_t), 16, 1); break;
            case 'p': serial_puts("0x"); serial_put_unsigned(va_arg(args, uint32_t), 16, 8); break;
            case '%': serial_putchar('%'); break;
            case '\0': p--; break; // stray '%' at the end
            default: serial_putchar('%'); serial_putchar(*p); break;
        }
    }
    serial_putchar('\n');
    va_end(args);
}
