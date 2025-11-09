#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "header/driver/framebuffer.h"
#include "header/stdlib/string.h"
#include "header/cpu/portio.h"

// State kursor global
static uint8_t cursor_row = 0;
static uint8_t cursor_col = 0;

void framebuffer_set_cursor(uint8_t r, uint8_t c) {
    uint16_t pos = (r * FRAMEBUFFER_WIDTH) + c;

    out(CURSOR_PORT_CMD, 14);
    out(CURSOR_PORT_DATA, (uint8_t)(pos >> 8));
    out(CURSOR_PORT_CMD, 15);
    out(CURSOR_PORT_DATA, (uint8_t)(pos & 0xFF));

    // Update state global
    cursor_row = r;
    cursor_col = c;
}

void framebuffer_write(uint8_t row, uint8_t col, char c, uint8_t fg, uint8_t bg) {
    uint16_t index = (row * FRAMEBUFFER_WIDTH) + col;
    uint16_t byte_offset = index * 2;
    uint8_t *fb = (uint8_t*) FRAMEBUFFER_MEMORY_OFFSET;
    
    fb[byte_offset] = (uint8_t)c;
    fb[byte_offset + 1] = (bg << 4) | (fg & 0x0F);
}

void framebuffer_clear(void) {
    uint8_t *fb = (uint8_t*) FRAMEBUFFER_MEMORY_OFFSET;
    uint8_t color = 0x07; // Fg Putih, Bg Hitam

    for (int i = 0; i < FRAMEBUFFER_WIDTH * FRAMEBUFFER_HEIGHT; i++) {
        fb[i * 2] = ' ';
        fb[i * 2 + 1] = color;
    }

    framebuffer_set_cursor(0, 0);
}

// Helper untuk scrolling
static void framebuffer_scroll(void) {
    uint8_t *fb = (uint8_t*) FRAMEBUFFER_MEMORY_OFFSET;
    uint16_t size = FRAMEBUFFER_WIDTH * (FRAMEBUFFER_HEIGHT - 1) * 2;

    // Geser semua baris ke atas 1
    memmove(fb, fb + (FRAMEBUFFER_WIDTH * 2), size);

    // Bersihkan baris terakhir
    uint16_t last_row_offset = FRAMEBUFFER_WIDTH * (FRAMEBUFFER_HEIGHT - 1) * 2;
    uint8_t color = 0x07; // Fg Putih, Bg Hitam
    for (int i = 0; i < FRAMEBUFFER_WIDTH; i++) {
        fb[last_row_offset + i*2] = ' ';
        fb[last_row_offset + i*2 + 1] = color;
    }
}

void framebuffer_putchar(char c, uint8_t fg, uint8_t bg) {
    if (c == '\n') {
        // Newline
        cursor_col = 0;
        cursor_row++;
    } else if (c == '\b') {
        // Backspace
        if (cursor_col > 0) {
            cursor_col--;
            framebuffer_write(cursor_row, cursor_col, ' ', fg, bg);
        }
    } else {
        // Karakter biasa
        framebuffer_write(cursor_row, cursor_col, c, fg, bg);
        cursor_col++;
    }

    // Handle wrap
    if (cursor_col >= FRAMEBUFFER_WIDTH) {
        cursor_col = 0;
        cursor_row++;
    }

    // Handle scroll
    if (cursor_row >= FRAMEBUFFER_HEIGHT) {
        framebuffer_scroll();
        cursor_row = FRAMEBUFFER_HEIGHT - 1;
    }

    framebuffer_set_cursor(cursor_row, cursor_col);
}

void framebuffer_puts(const char* str, uint8_t fg, uint8_t bg) {
    while (*str != '\0') {
        framebuffer_putchar(*str, fg, bg);
        str++;
    }
}