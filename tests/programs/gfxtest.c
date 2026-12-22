// Exercises the graphics syscalls, used by tests/e2e_game.py.
// Usage inside tapOS: gfxtest <mode>
//   g  draw all 256 colours, wait for a key, exit WITHOUT restoring text mode
//   l  draw, then loop forever (Ctrl+C / kill)
//   c  draw, then crash with a page fault
//   k  raw keyboard: report the highest number of keys held together, end with Esc
//   t  start a tone and exit without stopping it
//   m  allocate every extra page and check that it is zeroed and writable
//   n  drawing without owning the screen must be ignored
#include <stdint.h>
#include "header/stdlib/syscall.h"

static uint8_t frame[VIDEO_FRAME_SIZE];
static uint8_t palette[VIDEO_PALETTE_SIZE];

static int8_t set_mode(uint32_t mode) {
    int8_t result = -1;
    // The shell marks us as foreground just after exec: allow it a moment to do so
    for (int i = 0; i < 20 && result != 0; i++) {
        syscall(SYSCALL_VIDEO_SET_MODE, mode, (uint32_t) &result, 0);
        if (result != 0) syscall(SYSCALL_SLEEP_MS, 25, 0, 0);
    }
    return result;
}

static void draw(void) {
    // Unique colours, so a screenshot must contain exactly 256 of them
    for (int i = 0; i < 256; i++) {
        palette[i * 3 + 0] = i & 63;
        palette[i * 3 + 1] = (i >> 6) * 21;
        palette[i * 3 + 2] = 63 - (i & 63);
    }
    for (int y = 0; y < VIDEO_HEIGHT; y++)
        for (int x = 0; x < VIDEO_WIDTH; x++)
            frame[y * VIDEO_WIDTH + x] = (y / 13 % 16) * 16 + x / 20;
    syscall(SYSCALL_VIDEO_PALETTE, (uint32_t) palette, 0, 0);
    syscall(SYSCALL_VIDEO_BLIT, (uint32_t) frame, 0, 0);
}

// Exit code = most keys down at the same time
static int test_keys(void) {
    static uint8_t down[256];
    int8_t result = -1;
    for (int i = 0; i < 20 && result != 0; i++) {
        syscall(SYSCALL_KEYBOARD_RAW, 1, (uint32_t) &result, 0);
        if (result != 0) syscall(SYSCALL_SLEEP_MS, 25, 0, 0);
    }
    if (result != 0) return 100;
    int held = 0, most = 0;
    while (1) {
        uint16_t event = 0;
        syscall(SYSCALL_KEY_EVENT, (uint32_t) &event, 0, 0);
        if (event == 0) { syscall(SYSCALL_SLEEP_MS, 5, 0, 0); continue; }
        uint8_t code = event & KEY_EVENT_CODE_MASK;
        uint8_t pressed = (event & KEY_EVENT_PRESSED) != 0;
        if (code == 1 && pressed) return held == 0 ? most : 101; // Esc; 101 = a release was missed
        held += pressed - down[code];
        down[code] = pressed;
        if (held > most) most = held;
    }
}

// Exit code = number of extra pages, 0 = a page was dirty
static int test_memory(void) {
    int pages = 0;
    while (1) {
        uint32_t address = 0;
        syscall(SYSCALL_PAGE_ALLOC, (uint32_t) &address, 0, 0);
        if (address == 0) return pages;
        volatile uint32_t *words = (volatile uint32_t*) address;
        for (uint32_t i = 0; i < 1024 * 1024; i += 511) {
            if (words[i] != 0) return 0;
            words[i] = 0xDEADBEEF;
        }
        pages++;
    }
}

int main(int argc, char **argv) {
    char mode = argc > 1 ? argv[1][0] : 'g';
    if (mode == 'n') { draw(); return 7; }
    if (mode == 'k') return test_keys();
    if (mode == 't') { syscall(SYSCALL_SPEAKER_SET, 440, 0, 0); return 0; }
    if (mode == 'm') return test_memory();
    if (set_mode(VIDEO_MODE_GRAPHICS) != 0) return 1;
    draw();
    if (mode == 'c') *(volatile uint32_t*) 0xC0100000 = 1;
    if (mode == 'l') for (;;) { }
    char c = 0;
    syscall(SYSCALL_GETCHAR, (uint32_t) &c, GETCHAR_BLOCKING, 0);
    return 0;
}
