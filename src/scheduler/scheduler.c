#include "header/scheduler/scheduler.h"
#include "header/cpu/portio.h"
#include "header/cpu/interrupt.h"
#include "header/process/process.h"
#include "header/driver/framebuffer.h"
#include "header/stdlib/string.h"

// Konfigurasi Timer (1000 Hz / 1 ms interval)
#define PIT_MAX_FREQUENCY           1193182
#define PIT_TIMER_FREQUENCY         1000
#define PIT_TIMER_COUNTER           (PIT_MAX_FREQUENCY / PIT_TIMER_FREQUENCY)
#define PIT_COMMAND_REGISTER_PIO    0x43
#define PIT_COMMAND_VALUE_BINARY_MODE 0b0
#define PIT_COMMAND_VALUE_OPR_SQUARE_WAVE (0b011 << 1)
#define PIT_COMMAND_VALUE_ACC_LOHIBYTE (0b11 << 4)
#define PIT_COMMAND_VALUE_CHANNEL   (0b00 << 6)
#define PIT_COMMAND_VALUE           (PIT_COMMAND_VALUE_BINARY_MODE | PIT_COMMAND_VALUE_OPR_SQUARE_WAVE | PIT_COMMAND_VALUE_ACC_LOHIBYTE | PIT_COMMAND_VALUE_CHANNEL)
#define PIT_CHANNEL_0_DATA_PIO      0x40

static int current_process_index = -1;

// Number of timer interrupts since scheduler_init(), 1 tick ~= 1 ms
static volatile uint32_t timer_ticks = 0;

void scheduler_timer_tick(void) {
    timer_ticks++;
}

uint32_t scheduler_get_ticks(void) {
    return timer_ticks;
}

void scheduler_sleep_ms(uint32_t ms) {
    uint32_t start = timer_ticks;
    while ((uint32_t) (timer_ticks - start) < ms) {
        // Idle until the next interrupt. "sti; hlt" is atomic (sti only takes effect
        // after the next instruction), so the wake-up interrupt cannot be missed.
        // The timer handler round-robins to other processes meanwhile.
        __asm__ volatile("sti; hlt; cli" ::: "memory");
    }
}

static void scheduler_halt_no_process(void) {
    extern void kernel_puts(const char* str, uint32_t count, uint8_t color);
    const char *msg = "\n[tapOS] No process left to run. System halted.\n";
    kernel_puts(msg, strlen(msg), 0x0C);
    while (true) {
        __asm__ volatile("cli; hlt");
    }
}

void activate_timer_interrupt(void) {
    __asm__ volatile("cli");
    uint32_t pit_timer_counter_to_fire = PIT_TIMER_COUNTER;
    out(PIT_COMMAND_REGISTER_PIO, PIT_COMMAND_VALUE);
    out(PIT_CHANNEL_0_DATA_PIO, (uint8_t) (pit_timer_counter_to_fire & 0xFF));
    out(PIT_CHANNEL_0_DATA_PIO, (uint8_t) ((pit_timer_counter_to_fire >> 8) & 0xFF));
    
    // Unmask IRQ0 pada PIC
    out(PIC1_DATA, in(PIC1_DATA) & ~(1 << IRQ_TIMER));
    __asm__ volatile("sti");
}

void scheduler_init(void) {
    activate_timer_interrupt();
    current_process_index = -1; 
}

void scheduler_switch_to_next_process(void) {
    int next_process_index = -1;
    
    // 1. Round Robin: Cari proses READY/RUNNING setelah current_process_index
    for (int i = current_process_index + 1; i < PROCESS_COUNT_MAX; i++) {
        if (_process_list[i].metadata.state != PROCESS_STATE_TERMINATED && 
            _process_list[i].metadata.pid != 0) {
            next_process_index = i;
            break;
        }
    }

    // 2. Jika tidak ketemu, wrap around dari awal
    if (next_process_index == -1) {
        for (int i = 0; i <= current_process_index; i++) {
            if (_process_list[i].metadata.state != PROCESS_STATE_TERMINATED && 
                _process_list[i].metadata.pid != 0) {
                next_process_index = i;
                break;
            }
        }
    }

    // Tidak ada proses yang bisa dijalankan sama sekali (semua sudah exit / di-kill).
    // Kembali ke caller tidak aman: address space proses terakhir sudah dibebaskan.
    if (next_process_index == -1) scheduler_halt_no_process();

    uintptr_t kernel_stack_base = (uintptr_t) process_kernel_stacks[next_process_index];
    uint32_t new_kernel_stack_top = kernel_stack_base + KERNEL_PROCESS_STACK_SIZE;
    
    _interrupt_tss_entry.esp0 = new_kernel_stack_top;

    struct ProcessControlBlock *next_pcb = &_process_list[next_process_index];
    struct ProcessControlBlock *prev_pcb = NULL;

    if (current_process_index != -1) {
        prev_pcb = &_process_list[current_process_index];
        // Jika proses lama masih RUNNING, ubah jadi READY agar bisa dipilih lagi nanti
        if (prev_pcb->metadata.state == PROCESS_STATE_RUNNING) {
            prev_pcb->metadata.state = PROCESS_STATE_READY;
        }
    }

    next_pcb->metadata.state = PROCESS_STATE_RUNNING;
    current_process_index = next_process_index;

    // Lakukan Context Switch Low-Level
    if (prev_pcb != NULL) {
        process_context_switch(&prev_pcb->context, &next_pcb->context);
    } else {
        // Kasus awal booting (belum ada previous process)
        struct Context dummy_context; 
        process_context_switch(&dummy_context, &next_pcb->context);
    }
}