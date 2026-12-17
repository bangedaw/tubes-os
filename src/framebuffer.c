#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "header/driver/framebuffer.h"
#include "header/stdlib/string.h"
#include "header/cpu/portio.h"

void framebuffer_set_cursor(uint8_t r, uint8_t c) {
    if (r >= FRAMEBUFFER_HEIGHT || c >= FRAMEBUFFER_WIDTH) return;
    uint16_t pos = (r * 80) + c;

    out(CURSOR_PORT_CMD, 14);
    out(CURSOR_PORT_DATA, (uint8_t)(pos >> 8));

    out(CURSOR_PORT_CMD, 15);
    out(CURSOR_PORT_DATA, (uint8_t)(pos & 0xFF));
}

void framebuffer_write(uint8_t row, uint8_t col, char c, uint8_t fg, uint8_t bg) {
    // Outside the 80x25 screen: ignore instead of writing past VGA memory
    if (row >= FRAMEBUFFER_HEIGHT || col >= FRAMEBUFFER_WIDTH) return;
    uint16_t index = (row * 80) + col;
    uint16_t byte_offset = index * 2;
    uint8_t *framebuffer = (uint8_t*) FRAMEBUFFER_MEMORY_OFFSET;
    
    // Tulis karakter
    framebuffer[byte_offset] = (uint8_t)c;
    
    framebuffer[byte_offset + 1] = (bg << 4) | (fg & 0x0F);
}

void framebuffer_clear(void) {
    uint8_t *framebuffer = (uint8_t*) FRAMEBUFFER_MEMORY_OFFSET;
    
    // Clear semua layar dengan spasi
    for (int i = 0; i < 80 * 25; i++) {
        framebuffer[i * 2] = ' ';      // Karakter spasi
        framebuffer[i * 2 + 1] = 0x07; // Putih on hitam (fg=7, bg=0)
    }

    framebuffer_set_cursor(0, 0);
}

void framebuffer_puts_at(uint8_t row, uint8_t col, const char* str, uint8_t fg, uint8_t bg) {
    for (int i = 0; str[i] != '\0' && col + i < FRAMEBUFFER_WIDTH; i++) {
        framebuffer_write(row, col + i, str[i], fg, bg);
    }
}

void framebuffer_write_buffer(uint8_t *buffer) {
    uint8_t *framebuffer = (uint8_t*) FRAMEBUFFER_MEMORY_OFFSET;
    memcpy(framebuffer, buffer, 80 * 25 * 2);
}