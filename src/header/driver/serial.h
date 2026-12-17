#ifndef _SERIAL_H
#define _SERIAL_H

#include <stdint.h>
#include <stdbool.h>

/*
 * Serial port COM1 (16550 UART) driver, used as a debug / log console.
 * QEMU forwards it to the host with "-serial stdio" or "-serial file:<path>".
 */

#define SERIAL_COM1_PORT 0x3F8

/**
 * Initialize COM1 at 115200 baud, 8N1. Safe to call when no UART exists:
 * the loopback self-test fails and every serial function becomes a no-op.
 */
void serial_init(void);

/**
 * @return true if serial_init() found a working UART
 */
bool serial_is_ready(void);

/**
 * Send one character. '\n' is sent as "\r\n" so terminals render it correctly.
 */
void serial_putchar(char c);

void serial_puts(const char *str);

/**
 * Kernel log to the serial port only (never to the screen), prefixed with "[tapOS] ".
 * Supports a small printf subset: %s %c %d %u %x %p %%
 */
void klog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
