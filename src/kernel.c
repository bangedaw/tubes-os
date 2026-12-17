#include <stdint.h>
#include <stdbool.h>
#include "header/cpu/gdt.h"
#include "header/kernel-entrypoint.h"
#include "header/cpu/idt.h"
#include "header/driver/framebuffer.h"
#include "header/cpu/interrupt.h"
#include "header/driver/keyboard.h"
#include "header/driver/disk.h"
#include "header/filesystem/ext2.h"
#include "header/stdlib/string.h"
#include "header/memory/paging.h"
#include "header/process/process.h"
#include "header/scheduler/scheduler.h"
#include "header/driver/speaker.h"
#include "header/cpu/portio.h"
#include "header/driver/serial.h"

extern void load_gdt(struct GDTR* gdtr);
extern struct EXT2Superblock superblock;
extern struct PageDirectory _paging_kernel_page_directory;

static uint8_t k_row = 0;
static uint8_t k_col = 0;

/**
 * @brief Menggulung (scroll) layar ke atas sebanyak 1 baris.
 */
static void scroll_screen(void) {
    uint8_t *framebuffer = (uint8_t*) FRAMEBUFFER_MEMORY_OFFSET;
    uint16_t line_size_bytes = FRAMEBUFFER_WIDTH * 2;

    // Geser baris 1-24 ke 0-23
    memcpy(framebuffer, framebuffer + line_size_bytes, (FRAMEBUFFER_HEIGHT - 1) * line_size_bytes);

    // Bersihkan baris terakhir
    uint8_t *last_line = framebuffer + (FRAMEBUFFER_HEIGHT - 1) * line_size_bytes;
    for (uint16_t i = 0; i < FRAMEBUFFER_WIDTH; i++) {
        last_line[i * 2] = ' ';
        last_line[i * 2 + 1] = 0x07;
    }

    uint8_t *second_last_line = framebuffer + (FRAMEBUFFER_HEIGHT - 2) * line_size_bytes;
    for (uint16_t i = 71; i < 80; i++) {
        second_last_line[i * 2] = ' '; 
        second_last_line[i * 2 + 1] = 0x07;
    }

    // Reset kursor baris terakhir
    k_row = FRAMEBUFFER_HEIGHT - 1;
    k_col = 0;
    framebuffer_set_cursor(k_row, k_col);
}

void kernel_putchar(char c, uint8_t color) {
    // Mirror the console to the serial port so the host can log / test it
    if (c == '\b') serial_puts("\b \b");
    else serial_putchar(c);

    if (c == '\n') {
        k_row++;
        k_col = 0;
    } else if (c == '\b') {
        if (k_col > 0) k_col--;
        framebuffer_write(k_row, k_col, ' ', 0xF, 0);
    } else {
        framebuffer_write(k_row, k_col, c, color & 0x0F, color >> 4);
        k_col++;
    }

    if (k_col >= FRAMEBUFFER_WIDTH) {
        k_col = 0;
        k_row++;
    }

    if (k_row >= FRAMEBUFFER_HEIGHT) {
        scroll_screen();
    }

    framebuffer_set_cursor(k_row, k_col);
}

/**
 * Clear the screen AND reset the kernel text position, so the next output starts
 * at the top-left (framebuffer_clear alone left k_row/k_col at the old position).
 */
void kernel_clear_screen(void) {
    framebuffer_clear();
    k_row = 0;
    k_col = 0;
    framebuffer_set_cursor(0, 0);
}

/**
 * Move the text cursor by `delta` cells (negative = left) without erasing anything.
 * Wraps across rows. Used by the shell for line editing.
 */
void kernel_move_cursor(int32_t delta) {
    int32_t position = (int32_t) k_row * FRAMEBUFFER_WIDTH + k_col + delta;
    int32_t last = FRAMEBUFFER_WIDTH * FRAMEBUFFER_HEIGHT - 1;
    if (position < 0) position = 0;
    if (position > last) position = last;
    k_row = position / FRAMEBUFFER_WIDTH;
    k_col = position % FRAMEBUFFER_WIDTH;
    framebuffer_set_cursor(k_row, k_col);

    // Mirror on the serial console with ANSI cursor movement (ESC [ n D / ESC [ n C)
    if (delta != 0) {
        uint32_t amount = delta < 0 ? (uint32_t) -delta : (uint32_t) delta;
        char digits[11];
        int n = 0;
        do { digits[n++] = '0' + amount % 10; amount /= 10; } while (amount > 0);
        serial_puts("\x1b[");
        while (n > 0) serial_putchar(digits[--n]);
        serial_putchar(delta < 0 ? 'D' : 'C');
    }
}

void kernel_puts(const char* str, uint32_t count, uint8_t color) {
    for (uint32_t i = 0; i < count; i++) {
        kernel_putchar(str[i], color);
    }
}

void show_splash_screen() {
    framebuffer_clear();
    
    for(int i=0; i<FRAMEBUFFER_WIDTH*FRAMEBUFFER_HEIGHT; i++) {
        framebuffer_write(i/FRAMEBUFFER_WIDTH, i%FRAMEBUFFER_WIDTH, ' ', 0xF, 0x1);
    }

    // Logo ASCII
    const char* logo[] = {
        "\xDB\xDB\xDB\xDB\xDB\xDB\xDB\xDB\xD7 \xDB\xDB\xDB\xDB\xDB\xD7 \xDB\xDB\xDB\xDB\xDB\xDB\xD7  \xDB\xDB\xDB\xDB\xDB\xDB\xD7 \xDB\xDB\xDB\xDB\xDB\xDB\xDB\xD7",
        "\xD9\xDC\xDC\xDB\xDB\xD4\xDC\xDC\xBC\xDB\xDB\xD4\xDC\xDC\xDB\xDB\xD7\xDB\xDB\xD4\xDC\xDC\xDB\xDB\xD7\xDB\xDB\xD4\xDC\xDC\xDC\xDB\xDB\xD7\xDB\xDB\xD4\xDC\xDC\xDC\xDC\xBC",
        "   \xDB\xDB\xBA   \xDB\xDB\xDB\xDB\xDB\xDB\xDB\xBA\xDB\xDB\xDB\xDB\xDB\xDB\xD4\xBC\xDB\xDB\xBA   \xDB\xDB\xBA\xDB\xDB\xDB\xDB\xDB\xDB\xDB\xD7",
        "   \xDB\xDB\xBA   \xDB\xDB\xD4\xDC\xDC\xDB\xDB\xBA\xDB\xDB\xD4\xDC\xDC\xDC\xBC \xDB\xDB\xBA   \xDB\xDB\xBA\xD9\xDC\xDC\xDC\xDC\xDB\xDB\xBA",
        "   \xDB\xDB\xBA   \xDB\xDB\xBA  \xDB\xDB\xBA\xDB\xDB\xBA     \xD9\xDB\xDB\xDB\xDB\xDB\xDB\xD4\xBC\xDB\xDB\xDB\xDB\xDB\xDB\xDB\xBA",
        "   \xD9\xDC\xBC   \xD9\xDC\xBC  \xD9\xDC\xBC\xD9\xDC\xBC      \xD9\xDC\xDC\xDC\xDC\xDC\xBC \xD9\xDC\xDC\xDC\xDC\xDC\xDC\xBC"
    };

    int start_row = 8;
    for (int i=0; i<6; i++) {
        int col = (FRAMEBUFFER_WIDTH - strlen(logo[i])) / 2;
        int r = start_row + i;
        for(uint32_t j=0; j<strlen(logo[i]); j++) { 
            framebuffer_write(r, col + j, logo[i][j], 0xE, 0x1); // Kuning on Biru
        }
    }

    const char* msg = "Initializing System... Please Wait.";
    int msg_col = (FRAMEBUFFER_WIDTH-strlen(msg))/2;
    for(uint32_t j=0; j<strlen(msg); j++) {
        framebuffer_write(16, msg_col + j, msg[j], 0xF, 0x1);
    }

    framebuffer_write(18, 29, '[', 0xF, 0x1);
    framebuffer_write(18, 50, ']', 0xF, 0x1);
    
    for(int i=0; i<20; i++) {
        framebuffer_write(18, 30+i, '=', 0xA, 0x1); // Hijau
        for(volatile int d=0; d<20000000; d++); // Delay loop
    }
    
    // Clear screen sebelum masuk shell agar bersih
    framebuffer_clear();
    k_row = 0; k_col = 0; // Reset kursor kernel
    framebuffer_set_cursor(0,0);
}

/**
 * Fungsi Shutdown dengan Animasi
 */
void power_off(void) {
    framebuffer_clear();
    
    // 1. Tampilkan Pesan
    const char* msg = "Shutting Down System...";
    int msg_col = (FRAMEBUFFER_WIDTH - strlen(msg)) / 2;
    int row = 10;
    
    for(uint32_t j=0; j<strlen(msg); j++) {
        framebuffer_write(row, msg_col + j, msg[j], 0xC, 0x0); // Merah on Hitam
    }

    // 2. Gambar Frame Progress Bar
    framebuffer_write(row + 2, 29, '[', 0xF, 0x0);
    framebuffer_write(row + 2, 50, ']', 0xF, 0x0);
    
    // 3. Animasi Loading (Reverse atau lambat)
    for(int i=0; i<20; i++) {
        framebuffer_write(row + 2, 30+i, '=', 0x4, 0x0); // Merah
        // Delay loop
        for(volatile int d=0; d<5000000; d++); 
    }

    // 4. Animasi Selesai - Layar Hitam
    for(volatile int d=0; d<10000000; d++); 
    framebuffer_clear();

    // 5. Kirim Sinyal Shutdown ke QEMU/Bochs
    // Metode 1: QEMU modern (> v2.0)
    out16(0x604, 0x2000); 
    
    // Metode 2: Bochs / QEMU lama
    out16(0xB004, 0x2000);

    // Jika gagal (hardware asli), hang forever
    while(1) {
        __asm__ volatile("hlt");
    }
}

void kernel_setup(void) {
    serial_init();
    klog("booting, serial console ready");
    load_gdt(&_gdt_gdtr);
    pic_remap();
    initialize_idt();
    activate_keyboard_interrupt();
    framebuffer_clear();
    framebuffer_set_cursor(0, 0);
    klog("GDT, IDT and PIC initialized");

    initialize_filesystem_ext2();
    klog("filesystem mounted: %u/%u blocks free, %u inodes free",
         superblock.s_free_blocks_count, superblock.s_blocks_count, superblock.s_free_inodes_count);
    gdt_install_tss();
    set_tss_register();

    show_splash_screen();
    speaker_beep();
    // --- SETUP PROCESS SHELL ---
    char *argv[] = {"shell"};
    struct ProcessCreateRequest request = {
        .executable_path = "shell",
        .argc            = 1,
        .argv            = argv
    };

    set_tss_kernel_current_stack();
    int32_t pid = process_create_user_process(request);
    
    if (pid < 0) {
        const char *msg = "PANIC: Failed to create shell process\n";
        kernel_puts(msg, strlen(msg), 0xC);
        while(true);
    }

    klog("starting scheduler");
    scheduler_init();
    scheduler_switch_to_next_process();

    while (true);
}