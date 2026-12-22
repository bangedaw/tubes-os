// Exercises the graphics syscalls, used by tests/e2e_game.py.
// Usage inside tapOS: gfxtest <mode>
//   g  draw all 256 colours, wait for a key, exit WITHOUT restoring text mode
//   l  draw, then loop forever (Ctrl+C / kill)
//   c  draw, then crash with a page fault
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

int main(int argc, char **argv) {
    char mode = argc > 1 ? argv[1][0] : 'g';
    if (mode == 'n') { draw(); return 7; }
    if (set_mode(VIDEO_MODE_GRAPHICS) != 0) return 1;
    draw();
    if (mode == 'c') *(volatile uint32_t*) 0xC0100000 = 1;
    if (mode == 'l') for (;;) { }
    char c = 0;
    syscall(SYSCALL_GETCHAR, (uint32_t) &c, GETCHAR_BLOCKING, 0);
    return 0;
}
