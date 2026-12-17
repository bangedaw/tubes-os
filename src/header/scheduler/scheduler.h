/**
 * src/header/scheduler/scheduler.h
 */
#ifndef _SCHEDULER_H
#define _SCHEDULER_H

#include "header/process/process.h"

/**
 * Inisialisasi scheduler.
 * Mengaktifkan Timer Interrupt (IRQ0) dengan frekuensi tertentu.
 */
void scheduler_init(void);

/**
 * Fungsi utama scheduler.
 * Dipanggil oleh Interrupt Handler saat IRQ0 (Timer) terjadi.
 * Memilih proses selanjutnya (Round Robin) dan melakukan context switch.
 */
void scheduler_switch_to_next_process(void);

/**
 * Fungsi low-level untuk menyimpan context proses saat ini dan load context proses baru.
 * Diimplementasikan dalam Assembly (context-switch.s).
 * * @param prev_context Pointer ke struct Context milik proses yang sedang berjalan (untuk disimpan).
 * @param next_context Pointer ke struct Context milik proses yang akan dijalankan.
 */
void process_context_switch(struct Context *prev_context, struct Context *next_context);

/**
 * Mengaktifkan Timer Interrupt pada PIC.
 * Frekuensi diatur agar interrupt terjadi secara periodik.
 */
void activate_timer_interrupt(void);

/**
 * Dipanggil oleh handler IRQ0 setiap tick timer (1000 Hz).
 */
void scheduler_timer_tick(void);

/**
 * @return jumlah tick timer sejak scheduler_init() (1 tick ~= 1 ms)
 */
uint32_t scheduler_get_ticks(void);

/**
 * Proses saat ini tidur minimal `ms` milidetik (status BLOCKED, tidak dijadwalkan
 * sama sekali sampai waktunya). Hanya dari konteks syscall setelah scheduler_init().
 */
void scheduler_sleep_ms(uint32_t ms);

/**
 * Tandai proses saat ini BLOCKED dengan alasan `reason` lalu jalankan proses lain.
 * Kembali setelah proses ini dibangunkan dan mendapat CPU lagi.
 * Field pendukung (block_wake_tick / block_wait_pid) harus sudah diisi caller.
 */
void scheduler_block_current(PROCESS_BLOCK_REASON reason);

/**
 * @return PCB proses yang terakhir dijadwalkan (bisa BLOCKED saat CPU idle), NULL sebelum boot selesai
 */
struct ProcessControlBlock* scheduler_get_current_pcb(void);

#endif