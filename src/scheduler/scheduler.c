#include "header/scheduler/scheduler.h"
#include "header/cpu/portio.h"
#include "header/cpu/interrupt.h"
#include "header/process/process.h"
#include "header/driver/framebuffer.h"
#include "header/stdlib/string.h"
#include "header/driver/keyboard.h"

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

static bool has_live_process(void) {
    for (int i = 0; i < PROCESS_COUNT_MAX; i++) {
        if (process_is_alive(&_process_list[i])) return true;
    }
    return false;
}

static void scheduler_halt_no_process(void) {
    extern void kernel_puts(const char* str, uint32_t count, uint8_t color);
    const char *msg = "\n[tapOS] No process left to run. System halted.\n";
    kernel_puts(msg, strlen(msg), 0x0C);
    while (true) {
        __asm__ volatile("cli; hlt");
    }
}

/**
 * Move BLOCKED processes whose condition is now satisfied back to READY.
 * (Processes waiting for a child are woken directly by process_exit.)
 */
static void wake_blocked_processes(void) {
    for (int i = 0; i < PROCESS_COUNT_MAX; i++) {
        struct ProcessControlBlock *pcb = &_process_list[i];
        if (pcb->metadata.pid == 0 || pcb->metadata.state != PROCESS_STATE_BLOCKED) continue;

        bool wake = false;
        switch (pcb->metadata.block_reason) {
            case PROCESS_BLOCK_SLEEP:
                wake = (int32_t) (timer_ticks - pcb->metadata.block_wake_tick) >= 0;
                break;
            case PROCESS_BLOCK_KEYBOARD:
                wake = keyboard_has_input();
                break;
            case PROCESS_BLOCK_NONE:
                wake = true;
                break;
            default:
                break;
        }
        if (wake) {
            pcb->metadata.block_reason = PROCESS_BLOCK_NONE;
            pcb->metadata.state = PROCESS_STATE_READY;
        }
    }
}

/**
 * Round robin: first READY process after the current one (the current process
 * itself is a candidate if it is still RUNNING). BLOCKED and ZOMBIE are skipped.
 * @return process index, or -1 if nothing can run right now
 */
static int pick_next_process(void) {
    wake_blocked_processes();
    for (int k = 1; k <= PROCESS_COUNT_MAX; k++) {
        int i = (current_process_index + k + PROCESS_COUNT_MAX) % PROCESS_COUNT_MAX;
        PROCESS_STATE state = _process_list[i].metadata.state;
        if (_process_list[i].metadata.pid != 0 &&
            (state == PROCESS_STATE_READY || state == PROCESS_STATE_RUNNING)) {
            return i;
        }
    }
    return -1;
}

struct ProcessControlBlock* scheduler_get_current_pcb(void) {
    if (current_process_index < 0) return NULL;
    return &_process_list[current_process_index];
}

void scheduler_block_current(PROCESS_BLOCK_REASON reason) {
    struct ProcessControlBlock *pcb = scheduler_get_current_pcb();
    if (pcb == NULL) return;
    pcb->metadata.block_reason = reason;
    pcb->metadata.state = PROCESS_STATE_BLOCKED;
    scheduler_switch_to_next_process(); // returns once woken up and scheduled again
}

void scheduler_sleep_ms(uint32_t ms) {
    struct ProcessControlBlock *pcb = scheduler_get_current_pcb();
    if (pcb == NULL || ms == 0) return;
    pcb->metadata.block_wake_tick = timer_ticks + ms;
    scheduler_block_current(PROCESS_BLOCK_SLEEP);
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

// True while the CPU waits in the idle loop below; interrupts must not reschedule then
static volatile bool scheduler_idling = false;

void scheduler_switch_to_next_process(void) {
    // Called from an IRQ that interrupted the idle loop: the idle loop itself
    // re-checks for runnable processes. Rescheduling here would nest a new idle
    // loop on every tick and overflow the kernel stack.
    if (scheduler_idling) return;

    int next_process_index;
    while ((next_process_index = pick_next_process()) == -1) {
        // Nobody can run: every live process is BLOCKED (or none is left)
        if (!has_live_process()) scheduler_halt_no_process();

        // Idle: halt the CPU until the next interrupt (timer tick, key press).
        // "sti; hlt" is atomic, so a wake-up interrupt cannot be missed.
        scheduler_idling = true;
        __asm__ volatile("sti; hlt; cli" ::: "memory");
        scheduler_idling = false;
    }

    struct ProcessControlBlock *next_pcb = &_process_list[next_process_index];

    if (next_process_index == current_process_index) {
        // Same process keeps the CPU (e.g. it was just woken up): no switch needed
        next_pcb->metadata.state = PROCESS_STATE_RUNNING;
        return;
    }

    uintptr_t kernel_stack_base = (uintptr_t) process_kernel_stacks[next_process_index];
    _interrupt_tss_entry.esp0 = kernel_stack_base + KERNEL_PROCESS_STACK_SIZE;

    struct ProcessControlBlock *prev_pcb = scheduler_get_current_pcb();
    if (prev_pcb != NULL && prev_pcb->metadata.state == PROCESS_STATE_RUNNING) {
        prev_pcb->metadata.state = PROCESS_STATE_READY;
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
