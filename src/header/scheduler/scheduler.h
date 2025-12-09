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

void scheduler_terminate_current_process(void);
int32_t scheduler_kill_process(uint32_t pid);
void scheduler_print_processes(void);


#endif