#ifndef _KEYBOARD_H
#define _KEYBOARD_H

#include <stdint.h>
#include <stdbool.h>
#include "../stdlib/string.h"

#define KEYBOARD_DATA_PORT 0x60
#define KEYBOARD_BUFFER_SIZE 256

// Scancode untuk tombol modifier
#define SCANCODE_LSHIFT_PRESSED  0x2A
#define SCANCODE_LSHIFT_RELEASED 0xAA
#define SCANCODE_RSHIFT_PRESSED  0x36
#define SCANCODE_RSHIFT_RELEASED 0xB6
#define SCANCODE_CTRL_PRESSED    0x1D
#define SCANCODE_CTRL_RELEASED   0x9D
#define SCANCODE_CAPSLOCK        0x3A
#define SCANCODE_EXTENDED_PREFIX 0xE0

// Extended scancodes (sent after the 0xE0 prefix)
#define SCANCODE_EXT_ARROW_UP    0x48
#define SCANCODE_EXT_ARROW_DOWN  0x50
#define SCANCODE_EXT_ARROW_LEFT  0x4B
#define SCANCODE_EXT_ARROW_RIGHT 0x4D

/*
 * Special (non-ASCII) key codes put into the keyboard buffer. Values >= 0x80 so they
 * never collide with ASCII or Ctrl+letter control codes (Ctrl+A..Z = 0x01..0x1A).
 */
#define KEY_ARROW_UP    ((char) 0x80)
#define KEY_ARROW_DOWN  ((char) 0x81)
#define KEY_ARROW_LEFT  ((char) 0x82)
#define KEY_ARROW_RIGHT ((char) 0x83)
#define KEY_CTRL_C      ((char) 0x03)

/**
 * KeyboardDriverState - Menyimpan semua state driver keyboard.
 *
 * @param lshift_pressed     True jika tombol shift kiri sedang ditekan
 * @param rshift_pressed     True jika tombol shift kanan sedang ditekan
 * @param ctrl_pressed       True jika tombol ctrl sedang ditekan
 * @param keyboard_input_on  Indikator apakah ISR keyboard aktif
 * @param buffer             Buffer untuk menyimpan input keyboard dalam ASCII
 * @param read_index         Indeks untuk membaca dari buffer
 * @param write_index        Indeks untuk menulis ke buffer
 */
struct KeyboardDriverState {
    bool lshift_pressed;
    bool rshift_pressed;
    bool ctrl_pressed;
    bool keyboard_input_on;
    bool capslock_on;
    bool extended_scancode; // previous byte was the 0xE0 prefix
    bool intercept_ctrl_c;  // a foreground program runs: Ctrl+C is a signal, not a key
    bool ctrl_c_pending;    // Ctrl+C pressed while intercepted, not yet delivered
    char buffer[KEYBOARD_BUFFER_SIZE];
    uint16_t read_index;
    uint16_t write_index;
} __attribute__((packed));


/* -- Driver Interfaces -- */

// Mengaktifkan ISR keyboard / mulai menerima input
void keyboard_state_activate(void);

// Menonaktifkan ISR keyboard
void keyboard_state_deactivate(void);

// Mengambil satu karakter dari buffer dan menghapusnya
void get_keyboard_buffer(char *buf);

// true jika buffer berisi minimal satu karakter
bool keyboard_has_input(void);

/**
 * Jika aktif, Ctrl+C tidak dimasukkan ke buffer tetapi dicatat sebagai sinyal
 * yang diambil kernel dengan keyboard_take_ctrl_c().
 */
void keyboard_set_ctrl_c_intercept(bool enable);

// true (sekali) jika ada Ctrl+C yang di-intercept dan belum diproses
bool keyboard_take_ctrl_c(void);

/* -- Keyboard Interrupt Service Routine -- */

/**
 * Menangani interupsi keyboard & memproses scancode menjadi karakter ASCII.
 */
void keyboard_isr(void);

#endif