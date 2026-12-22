#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "header/driver/framebuffer.h"
#include "header/driver/video.h"
#include "header/stdlib/string.h"
#include "header/cpu/portio.h"

#define SCREEN_BYTES (FRAMEBUFFER_WIDTH * FRAMEBUFFER_HEIGHT * 2)

/*
 * Copy of the text screen in RAM. Text is always written here, and to video memory
 * only while the text console is visible. A program in graphics mode is therefore not
 * disturbed by other processes that print, and the console comes back up to date.
 */
static uint8_t shadow[SCREEN_BYTES];
static uint16_t cursor_position = 0;

static void apply_cursor(void) {
    out(CURSOR_PORT_CMD, 14);
    out(CURSOR_PORT_DATA, (uint8_t)(cursor_position >> 8));

    out(CURSOR_PORT_CMD, 15);
    out(CURSOR_PORT_DATA, (uint8_t)(cursor_position & 0xFF));
}

static void show_shadow(void) {
    if (!video_is_graphics()) memcpy(FRAMEBUFFER_MEMORY_OFFSET, shadow, SCREEN_BYTES);
}

void framebuffer_restore(void) {
    show_shadow();
    apply_cursor();
}

void framebuffer_set_cursor(uint8_t r, uint8_t c) {
    if (r >= FRAMEBUFFER_HEIGHT || c >= FRAMEBUFFER_WIDTH) return;
    cursor_position = (r * FRAMEBUFFER_WIDTH) + c;
    if (!video_is_graphics()) apply_cursor();
}

void framebuffer_write(uint8_t row, uint8_t col, char c, uint8_t fg, uint8_t bg) {
    // Outside the 80x25 screen: ignore instead of writing past VGA memory
    if (row >= FRAMEBUFFER_HEIGHT || col >= FRAMEBUFFER_WIDTH) return;
    uint16_t byte_offset = ((row * FRAMEBUFFER_WIDTH) + col) * 2;
    uint8_t attribute = (bg << 4) | (fg & 0x0F);

    shadow[byte_offset] = (uint8_t) c;
    shadow[byte_offset + 1] = attribute;
    if (!video_is_graphics()) {
        uint8_t *framebuffer = FRAMEBUFFER_MEMORY_OFFSET;
        framebuffer[byte_offset] = (uint8_t) c;
        framebuffer[byte_offset + 1] = attribute;
    }
}

void framebuffer_scroll_up(void) {
    uint32_t line_bytes = FRAMEBUFFER_WIDTH * 2;
    memmove(shadow, shadow + line_bytes, SCREEN_BYTES - line_bytes);
    for (uint32_t i = SCREEN_BYTES - line_bytes; i < SCREEN_BYTES; i += 2) {
        shadow[i] = ' ';
        shadow[i + 1] = 0x07;
    }
    show_shadow();
}

void framebuffer_clear(void) {
    // Clear semua layar dengan spasi
    for (int i = 0; i < FRAMEBUFFER_WIDTH * FRAMEBUFFER_HEIGHT; i++) {
        shadow[i * 2] = ' ';      // Karakter spasi
        shadow[i * 2 + 1] = 0x07; // Putih on hitam (fg=7, bg=0)
    }
    show_shadow();
    framebuffer_set_cursor(0, 0);
}

void framebuffer_puts_at(uint8_t row, uint8_t col, const char* str, uint8_t fg, uint8_t bg) {
    for (int i = 0; str[i] != '\0' && col + i < FRAMEBUFFER_WIDTH; i++) {
        framebuffer_write(row, col + i, str[i], fg, bg);
    }
}

void framebuffer_write_buffer(uint8_t *buffer) {
    memcpy(shadow, buffer, SCREEN_BYTES);
    show_shadow();
}
