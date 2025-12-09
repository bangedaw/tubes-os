#include "header/scheduler/scheduler.h"
#include "header/cpu/portio.h"
#include "header/cpu/interrupt.h"
#include "header/process/process.h"
#include "header/driver/framebuffer.h"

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

extern void kernel_putchar(char c, uint8_t color);
extern void kernel_puts(const char* str, uint32_t count, uint8_t color);

static uint32_t str_len(const char *s) {
    uint32_t n = 0;
    while (s[n] != '\0') n++;
    return n;
}

static void print_uint(uint32_t v) {
    char buf[12];
    int n = 0;
    if (v == 0) {
        buf[n++] = '0';
    } else {
        while (v > 0) {
            buf[n++] = '0' + (v % 10);
            v /= 10;
        }
    }
    for (int i = n - 1; i >= 0; i--)
        kernel_putchar(buf[i], 0x0F);
}



void activate_timer_interrupt(void) {
    __asm__ volatile("cli");
    uint32_t pit_timer_counter_to_fire = PIT_TIMER_COUNTER;
    out(PIT_COMMAND_REGISTER_PIO, PIT_COMMAND_VALUE);
    out(PIT_CHANNEL_0_DATA_PIO, (uint8_t) (pit_timer_counter_to_fire & 0xFF));
    out(PIT_CHANNEL_0_DATA_PIO, (uint8_t) ((pit_timer_counter_to_fire >> 8) & 0xFF));
    out(PIC1_DATA, in(PIC1_DATA) & ~(1 << IRQ_TIMER));
    __asm__ volatile("sti");
}

void scheduler_init(void) {
    activate_timer_interrupt();
    current_process_index = -1; 
}

void scheduler_switch_to_next_process(void) {
    int next_process_index = -1;
    
    // 1. Cari proses selanjutnya (Round Robin)
    for (int i = current_process_index + 1; i < PROCESS_COUNT_MAX; i++) {
        if (_process_list[i].metadata.state == PROCESS_STATE_READY && 
            _process_list[i].metadata.pid != 0) {
            next_process_index = i;
            break;
        }
    }

    // 2. Jika tidak ketemu, scan dari awal (Wrap around)
    if (next_process_index == -1) {
        for (int i = 0; i <= current_process_index; i++) {
            if (_process_list[i].metadata.state == PROCESS_STATE_READY && 
                _process_list[i].metadata.pid != 0) {
                next_process_index = i;
                break;
            }
        }
    }

    // Jika tidak ada proses siap, kembali saja
    if (next_process_index == -1) return;

    // --- Update TSS ESP0 ---
    // Pastikan stack kernel valid untuk proses target
    uint32_t new_kernel_stack = (uint32_t) (process_kernel_stacks[next_process_index] + KERNEL_PROCESS_STACK_SIZE);
    _interrupt_tss_entry.esp0 = new_kernel_stack;

    struct ProcessControlBlock *next_pcb = &_process_list[next_process_index];
    struct ProcessControlBlock *prev_pcb = NULL;

    if (current_process_index != -1) {
        prev_pcb = &_process_list[current_process_index];
        if (prev_pcb->metadata.state == PROCESS_STATE_RUNNING) {
            prev_pcb->metadata.state = PROCESS_STATE_READY;
        }
    }

    next_pcb->metadata.state = PROCESS_STATE_RUNNING;
    current_process_index = next_process_index;

    if (prev_pcb != NULL) {
        process_context_switch(&prev_pcb->context, &next_pcb->context);
    } else {
        struct Context dummy_context; 
        process_context_switch(&dummy_context, &next_pcb->context);
    }
}

void scheduler_terminate_current_process(void) {
    if (current_process_index < 0)
        return;

    struct ProcessControlBlock *current = &_process_list[current_process_index];

    current->metadata.state = PROCESS_STATE_TERMINATED;
    current->metadata.pid   = 0;

    scheduler_switch_to_next_process();
}


int32_t scheduler_kill_process(uint32_t pid) {
    for (int i = 0; i < PROCESS_COUNT_MAX; i++) {
        if (_process_list[i].metadata.pid == pid &&
            _process_list[i].metadata.state != PROCESS_STATE_TERMINATED) {

            process_destroy(&_process_list[i]);

            if (i == current_process_index)
                scheduler_switch_to_next_process();

            return 0;   // sukses
        }
    }
    return -1;          // pid tidak ditemukan
}

void scheduler_print_processes(void) {
    kernel_puts("PID  STATE   NAME\n", 17, 0x0F);

    for (int i = 0; i < PROCESS_COUNT_MAX; i++) {
        if (_process_list[i].metadata.pid == 0)
            continue;
        if (_process_list[i].metadata.state == PROCESS_STATE_TERMINATED)
            continue;

        print_uint(_process_list[i].metadata.pid);
        kernel_puts("  ", 2, 0x0F);

        const char *state_str = "UNK";
        if (_process_list[i].metadata.state == PROCESS_STATE_READY)
            state_str = "READY";
        else if (_process_list[i].metadata.state == PROCESS_STATE_RUNNING)
            state_str = "RUN";

        kernel_puts(state_str, str_len(state_str), 0x0F);
        kernel_puts("  ", 2, 0x0F);

        uint32_t name_len = str_len(_process_list[i].metadata.name);
        kernel_puts(_process_list[i].metadata.name, name_len, 0x0F);
        kernel_puts("\n", 1, 0x0F);
    }
}

