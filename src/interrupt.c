#include "header/cpu/interrupt.h"
#include "header/driver/keyboard.h"
#include "header/cpu/gdt.h"
#include "header/driver/framebuffer.h"
#include "header/filesystem/ext2.h"
#include "header/scheduler/scheduler.h"
#include "header/driver/cmos.h"
#include "header/process/process.h"
#include "header/stdlib/string.h"
#include "header/driver/speaker.h"
#include "header/driver/serial.h"
#include "header/driver/video.h"
#include "header/driver/mouse.h"
#include "header/stdlib/syscall.h"

extern void kernel_putchar(char c, uint8_t color);
extern void kernel_puts(const char* str, uint32_t count, uint8_t color);
extern void power_off(void);
extern void kernel_clear_screen(void);
extern void kernel_move_cursor(int32_t delta);

/**
 * Variabel global untuk TSS.
 *
 */
struct TSSEntry _interrupt_tss_entry = {
    .ss0 = GDT_KERNEL_DATA_SEGMENT_SELECTOR,
    .esp0 = 0, // Akan di-set oleh set_tss_kernel_current_stack
};

/**
 * Mengatur stack pointer kernel (esp0) di TSS.
 *
 */
void set_tss_kernel_current_stack(void) {
    uint32_t stack_ptr;
    // Membaca base stack frame (ebp)
    __asm__ volatile ("mov %%ebp, %0": "=r"(stack_ptr) : /* <Empty> */);
    _interrupt_tss_entry.esp0 = stack_ptr;
}

void io_wait(void) {
    out(0x80, 0);
}

void pic_ack(uint8_t irq) {
    if (irq >= 8) out(PIC2_COMMAND, PIC_ACK);
    out(PIC1_COMMAND, PIC_ACK);
}

void pic_remap(void) {
    // Starts the initialization sequence in cascade mode
    out(PIC1_COMMAND, ICW1_INIT | ICW1_ICW4);
    io_wait();
    out(PIC2_COMMAND, ICW1_INIT | ICW1_ICW4);
    io_wait();
    out(PIC1_DATA, PIC1_OFFSET); // ICW2: Master PIC vector offset
    io_wait();
    out(PIC2_DATA, PIC2_OFFSET); // ICW2: Slave PIC vector offset
    io_wait();
    out(PIC1_DATA, 0b0100); // ICW3: tell Master PIC, slave PIC at IRQ2 (0000 0100)
    io_wait();
    out(PIC2_DATA, 0b0010); // ICW3: tell Slave PIC its cascade identity (0000 0010)
    io_wait();

    out(PIC1_DATA, ICW4_8086);
    io_wait();
    out(PIC2_DATA, ICW4_8086);
    io_wait();

    // Disable all interrupts
    out(PIC1_DATA, PIC_DISABLE_ALL_MASK);
    out(PIC2_DATA, PIC_DISABLE_ALL_MASK);
}

/* ============================ KERNEL PRINT HELPERS ============================ */

static void kprint(const char *str, uint8_t color) {
    kernel_puts(str, strlen(str), color);
}

static void kprint_hex(uint32_t value, uint8_t color) {
    char buf[11] = "0x00000000";
    for (int i = 9; i >= 2; i--) {
        buf[i] = "0123456789ABCDEF"[value & 0xF];
        value >>= 4;
    }
    kprint(buf, color);
}

static void kprint_dec(uint32_t value, uint8_t color) {
    char buf[11];
    int i = 10;
    buf[i] = '\0';
    do {
        buf[--i] = '0' + (value % 10);
        value /= 10;
    } while (value > 0);
    kprint(&buf[i], color);
}

/* ============================== CPU EXCEPTIONS =============================== */

static const char *exception_names[32] = {
    "Division By Zero", "Debug", "Non Maskable Interrupt", "Breakpoint",
    "Overflow", "Bound Range Exceeded", "Invalid Opcode", "Device Not Available",
    "Double Fault", "Coprocessor Segment Overrun", "Invalid TSS", "Segment Not Present",
    "Stack-Segment Fault", "General Protection Fault", "Page Fault", "Reserved",
    "x87 Floating-Point Exception", "Alignment Check", "Machine Check", "SIMD Floating-Point Exception",
    "Virtualization Exception", "Control Protection Exception", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved",
    "Hypervisor Injection Exception", "VMM Communication Exception", "Security Exception", "Reserved"
};

static bool interrupted_user_mode(struct InterruptFrame *frame) {
    return (frame->int_stack.cs & 0x3) == 0x3;
}

/**
 * Terminate the process that is currently running and switch to the next one.
 * Never returns to the terminated process.
 */
static void kill_current_process(const char *reason, int32_t exit_code) {
    struct ProcessControlBlock *pcb = process_get_current_running_pcb();
    if (pcb != NULL) {
        if (reason != NULL) {
            klog("killing pid %u '%s': %s", pcb->metadata.pid, pcb->metadata.name, reason);
            kprint("\n[tapOS] Process '", 0x0C);
            kprint(pcb->metadata.name, 0x0C);
            kprint("' (pid ", 0x0C);
            kprint_dec(pcb->metadata.pid, 0x0C);
            kprint(") killed: ", 0x0C);
            kprint(reason, 0x0C);
            kprint("\n", 0x0C);
        }
        process_exit(pcb->metadata.pid, exit_code);
    }
    scheduler_switch_to_next_process();
}

/**
 * Ctrl+C while a foreground program runs: terminate it with exit code 130.
 * Called from the keyboard IRQ.
 */
static void deliver_ctrl_c(struct InterruptFrame *frame) {
    uint32_t pid = process_get_foreground();
    struct ProcessControlBlock *target = process_get(pid);
    process_set_foreground(0);
    if (!process_is_alive(target)) return;

    klog("Ctrl+C: interrupting pid %u '%s'", pid, target->metadata.name);
    bool target_is_executing = target == scheduler_get_current_pcb() &&
                               target->metadata.state == PROCESS_STATE_RUNNING &&
                               interrupted_user_mode(frame);
    process_exit(pid, PROCESS_EXIT_INTERRUPTED);
    if (target_is_executing) {
        // We are on the dying process' kernel stack: never return to it
        scheduler_switch_to_next_process();
    }
    // Otherwise it was READY or BLOCKED: as a zombie it is simply never scheduled again
}

static void kernel_panic(struct InterruptFrame *frame) {
    __asm__ volatile("cli");
    video_force_text(); // the message must be visible
    uint32_t fault_addr;
    __asm__ volatile("mov %%cr2, %0" : "=r"(fault_addr));
    klog("KERNEL PANIC: %s at eip %p, error %x, cr2 %p", exception_names[frame->int_number],
         (void*) frame->int_stack.eip, frame->int_stack.error_code, (void*) fault_addr);
    kprint("\n*** KERNEL PANIC: ", 0x4F);
    kprint(exception_names[frame->int_number], 0x4F);
    kprint(" ***\n", 0x4F);
    kprint("EIP=", 0x0C); kprint_hex(frame->int_stack.eip, 0x0C);
    kprint(" ERR=", 0x0C); kprint_hex(frame->int_stack.error_code, 0x0C);
    if (frame->int_number == 0xE) {
        uint32_t cr2;
        __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
        kprint(" CR2=", 0x0C); kprint_hex(cr2, 0x0C);
    }
    kprint("\nSystem halted.\n", 0x0C);
    while (true) {
        __asm__ volatile("cli; hlt");
    }
}

static void handle_cpu_exception(struct InterruptFrame *frame) {
    if (interrupted_user_mode(frame)) {
        // A bug in a user program must not take the whole OS down
        kill_current_process(exception_names[frame->int_number], PROCESS_EXIT_CRASHED);
    }
    kernel_panic(frame);
}

void syscall_handler(struct InterruptFrame frame);

void main_interrupt_handler(struct InterruptFrame frame) {
    if (frame.int_number < 32) {
        handle_cpu_exception(&frame);
        return;
    }

    switch (frame.int_number) {
        case 0x30: // System Call
            syscall_handler(frame);
            break;

        case PIC1_OFFSET + IRQ_TIMER:
            pic_ack(IRQ_TIMER);
            scheduler_timer_tick();
            scheduler_switch_to_next_process();
            break;

        case PIC1_OFFSET + IRQ_KEYBOARD: // Vektor 0x21
            keyboard_isr();
            pic_ack(IRQ_KEYBOARD); // ACK untuk Hardware IRQ
            if (keyboard_take_ctrl_c()) deliver_ctrl_c(&frame);
            break;

        case PIC1_OFFSET + IRQ_MOUSE:
            mouse_isr();
            pic_ack(IRQ_MOUSE);
            break;

        // Default handler untuk IRQ lain
        default:
            if (frame.int_number >= PIC1_OFFSET && frame.int_number <= PIC2_OFFSET + 7) {
                pic_ack(frame.int_number - PIC1_OFFSET);
            }
            break;
    }
}

void activate_keyboard_interrupt(void) {
    out(PIC1_DATA, in(PIC1_DATA) & ~(1 << IRQ_KEYBOARD));
}

/* =========================== USER POINTER CHECKING =========================== */

/*
 * Every pointer received from user mode must point into a page owned by the calling
 * process. Otherwise a user program could make the kernel read / overwrite kernel
 * memory (e.g. pass 0xC0100000 as the "result" pointer).
 */
static bool user_page_owned(struct ProcessControlBlock *pcb, uint32_t addr) {
    for (uint32_t i = 0; i < pcb->memory.page_frame_used_count; i++) {
        if (((uint32_t) pcb->memory.virtual_addr_used[i] >> 22) == (addr >> 22)) {
            return true;
        }
    }
    return false;
}

static bool user_buffer_valid(uint32_t addr, uint32_t size) {
    struct ProcessControlBlock *pcb = process_get_current_running_pcb();
    if (pcb == NULL) return false;
    if (size == 0) return true;
    if (addr + size < addr) return false; // overflow

    uint32_t last = addr + size - 1;
    for (uint32_t page = addr >> 22; page <= (last >> 22); page++) {
        if (!user_page_owned(pcb, page << 22)) return false;
    }
    return true;
}

static bool user_string_valid(const char *str, uint32_t max_len) {
    struct ProcessControlBlock *pcb = process_get_current_running_pcb();
    if (pcb == NULL) return false;
    for (uint32_t i = 0; i < max_len; i++) {
        uint32_t addr = (uint32_t) str + i;
        if (addr < (uint32_t) str) return false; // overflow
        if ((i == 0 || (addr & 0x3FFFFF) == 0) && !user_page_owned(pcb, addr)) return false;
        if (str[i] == '\0') return true;
    }
    return false;
}

static bool user_request_valid(struct EXT2DriverRequest *req, bool needs_buffer) {
    if (!user_buffer_valid((uint32_t) req, sizeof(struct EXT2DriverRequest))) return false;
    if (!user_buffer_valid((uint32_t) req->name, req->name_len)) return false;
    if (needs_buffer && req->buffer_size > 0 && !user_buffer_valid((uint32_t) req->buf, req->buffer_size)) return false;
    return true;
}

static bool user_exec_request_valid(struct ProcessCreateRequest *req) {
    if (!user_buffer_valid((uint32_t) req, sizeof(struct ProcessCreateRequest))) return false;
    if (!user_string_valid(req->executable_path, 256)) return false;
    if (req->argc > 0 && !user_buffer_valid((uint32_t) req->argv, req->argc * sizeof(char*))) return false;
    for (uint32_t i = 0; i < req->argc; i++) {
        if (req->argv[i] != NULL && !user_string_valid(req->argv[i], 256)) return false;
    }
    return true;
}

// Kill the caller when it passes a bad pointer (the equivalent of a segfault)
#define REQUIRE_USER(cond) do { if (!(cond)) { kill_current_process("invalid pointer passed to syscall", PROCESS_EXIT_CRASHED); return; } } while (0)

/* ================================= SYSCALLS ================================== */

/*
 * One handler per system call, dispatched through syscall_table[] (indexed by
 * enum SyscallNumber from header/stdlib/syscall.h, shared with user programs).
 * Every handler receives the saved registers of the caller.
 */
typedef void (*SyscallHandler)(struct CPURegister *regs);

#define ARG_EBX (regs->general.ebx)
#define ARG_ECX (regs->general.ecx)
#define ARG_EDX (regs->general.edx)

static void sys_read(struct CPURegister *regs) {
    struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ARG_EBX;
    REQUIRE_USER(user_request_valid(req, true) && user_buffer_valid(ARG_ECX, sizeof(int8_t)));
    *((int8_t*) ARG_ECX) = read_file_sized(req);
}

static void sys_read_directory(struct CPURegister *regs) {
    struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ARG_EBX;
    REQUIRE_USER(user_buffer_valid(ARG_EBX, sizeof(struct EXT2DriverRequest)) &&
                 user_request_valid(req, req->buf != NULL) && user_buffer_valid(ARG_ECX, sizeof(int8_t)));
    *((int8_t*) ARG_ECX) = read_directory(req);
}

static void sys_write(struct CPURegister *regs) {
    struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ARG_EBX;
    REQUIRE_USER(user_request_valid(req, true) && user_buffer_valid(ARG_ECX, sizeof(int8_t)));
    *((int8_t*) ARG_ECX) = write(req);
}

static void sys_delete(struct CPURegister *regs) {
    struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ARG_EBX;
    REQUIRE_USER(user_request_valid(req, false) && user_buffer_valid(ARG_ECX, sizeof(int8_t)));
    *((int8_t*) ARG_ECX) = delete(*req);
}

static void sys_getchar(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_EBX, sizeof(char)));
    if (ARG_ECX & GETCHAR_BLOCKING) {
        // Sleep (no CPU used) until the keyboard IRQ has put a character in the buffer
        while (!keyboard_has_input()) {
            scheduler_block_current(PROCESS_BLOCK_KEYBOARD);
        }
    }
    get_keyboard_buffer((char*) ARG_EBX);
}

static void sys_putchar(struct CPURegister *regs) {
    kernel_putchar((char) ARG_EBX, (uint8_t) ARG_ECX);
}

static void sys_puts(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_EBX, ARG_ECX));
    kernel_puts((const char*) ARG_EBX, ARG_ECX, (uint8_t) ARG_EDX);
}

static void sys_keyboard_activate(struct CPURegister *regs) {
    (void) regs;
    keyboard_state_activate();
}

static void sys_find_entry(struct CPURegister *regs) {
    struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ARG_EBX;
    REQUIRE_USER(user_request_valid(req, false) && user_buffer_valid(ARG_ECX, sizeof(uint32_t)));
    *((uint32_t*) ARG_ECX) = find_entry_in_dir(req->parent_inode, req->name, req->name_len);
}

static void sys_clear_screen(struct CPURegister *regs) {
    (void) regs;
    kernel_clear_screen();
}

static void sys_exit(struct CPURegister *regs) {
    // crt0 passes the return value of main() in ebx
    kill_current_process(NULL, (int32_t) (ARG_EBX & 0xFF));
}

static void sys_exec(struct CPURegister *regs) {
    struct ProcessCreateRequest *req = (struct ProcessCreateRequest*) ARG_EBX;
    REQUIRE_USER(user_exec_request_valid(req) && user_buffer_valid(ARG_ECX, sizeof(int32_t)));
    *((int32_t*) ARG_ECX) = process_create_user_process(*req);
}

static void sys_ps(struct CPURegister *regs) {
    struct ProcessInfo *user_buffer = (struct ProcessInfo*) ARG_EBX;
    uint32_t max_count = ARG_ECX;
    REQUIRE_USER(max_count <= PROCESS_COUNT_MAX &&
                 user_buffer_valid(ARG_EBX, max_count * sizeof(struct ProcessInfo)));

    uint32_t count = 0;
    for (int i = 0; i < PROCESS_COUNT_MAX && count < max_count; i++) {
        if (_process_list[i].metadata.state != PROCESS_STATE_TERMINATED &&
            _process_list[i].metadata.pid != 0) {
            user_buffer[count].pid = _process_list[i].metadata.pid;
            user_buffer[count].parent_pid = _process_list[i].metadata.parent_pid;
            memcpy(user_buffer[count].name, _process_list[i].metadata.name, PROCESS_NAME_LENGTH_MAX);
            user_buffer[count].state = _process_list[i].metadata.state;
            count++;
        }
    }
    if (count < max_count) {
        user_buffer[count].pid = 0;
    }
}

static void sys_kill(struct CPURegister *regs) {
    struct ProcessControlBlock *self = process_get_current_running_pcb();
    if (self != NULL && self->metadata.pid == ARG_EBX) {
        // Killing yourself == exit. Do not touch the result pointer: the
        // address space it points to is about to be freed.
        kill_current_process(NULL, PROCESS_EXIT_KILLED);
        return;
    }
    REQUIRE_USER(user_buffer_valid(ARG_ECX, sizeof(bool)));
    *((bool*) ARG_ECX) = process_exit(ARG_EBX, PROCESS_EXIT_KILLED);
}

static void sys_get_time(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_EBX, sizeof(struct CMOSMessage)));
    struct CMOSMessage temp_msg;
    cmos_read(&temp_msg); // Baca dari hardware (Kernel Mode)
    *((struct CMOSMessage*) ARG_EBX) = temp_msg;
}

static void sys_puts_at(struct CPURegister *regs) {
    // Clipped to the screen by framebuffer_puts_at
    REQUIRE_USER(user_string_valid((const char*) ARG_EBX, FRAMEBUFFER_WIDTH * FRAMEBUFFER_HEIGHT));
    framebuffer_puts_at((uint8_t) ARG_ECX, (uint8_t) ARG_EDX, (const char*) ARG_EBX, 0xF, 0);
}

/**
 * wait(pid, result, flags): collect the exit code of a child (pid 0 = any child).
 * Blocks (no CPU used) until a matching child exits, unless WAIT_NOHANG.
 */
static void sys_wait(struct CPURegister *regs) {
    uint32_t wanted_pid = ARG_EBX;
    struct WaitResult *result = (struct WaitResult*) ARG_ECX;
    uint32_t flags = ARG_EDX;
    REQUIRE_USER(ARG_ECX == 0 || user_buffer_valid(ARG_ECX, sizeof(struct WaitResult)));

    struct ProcessControlBlock *self = process_get_current_running_pcb();
    int32_t reaped_pid = -1;
    int32_t exit_code = 0;

    while (self != NULL) {
        bool has_matching_child = false;
        for (int i = 0; i < PROCESS_COUNT_MAX; i++) {
            struct ProcessControlBlock *child = &_process_list[i];
            if (child->metadata.pid == 0 || child->metadata.parent_pid != self->metadata.pid) continue;
            if (wanted_pid != 0 && child->metadata.pid != wanted_pid) continue;
            if (child->metadata.state == PROCESS_STATE_ZOMBIE) {
                reaped_pid = child->metadata.pid;
                exit_code = child->metadata.exit_code;
                process_reap(child);
                goto done;
            }
            if (process_is_alive(child)) has_matching_child = true;
        }

        if (!has_matching_child) { reaped_pid = -1; break; } // nothing to wait for
        if (flags & WAIT_NOHANG) { reaped_pid = 0; break; }

        // Sleep until process_exit() of a matching child wakes us up
        self->metadata.block_wait_pid = wanted_pid;
        scheduler_block_current(PROCESS_BLOCK_WAIT_CHILD);
    }

done:
    if (result != NULL) {
        result->pid = reaped_pid;
        result->exit_code = exit_code;
    }
}

static uint32_t current_pid(void) {
    struct ProcessControlBlock *self = process_get_current_running_pcb();
    return self != NULL ? self->metadata.pid : 0;
}

static void sys_beep(struct CPURegister *regs) {
    (void) regs;
    speaker_tone(current_pid(), 500, 40);
}

static void sys_shutdown(struct CPURegister *regs) {
    (void) regs;
    power_off();
}

static void sys_framebuffer_write(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_EBX, FRAMEBUFFER_WIDTH * FRAMEBUFFER_HEIGHT * 2));
    framebuffer_write_buffer((uint8_t*) ARG_EBX);
}

static void sys_tone(struct CPURegister *regs) {
    speaker_tone(current_pid(), ARG_EBX, ARG_ECX); // frequency 0 = rest
}

static void sys_uptime_ms(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_EBX, sizeof(uint32_t)));
    *((uint32_t*) ARG_EBX) = scheduler_get_ticks();
}

static void sys_sleep_ms(struct CPURegister *regs) {
    scheduler_sleep_ms(ARG_EBX); // other processes keep running
}

static void sys_rename(struct CPURegister *regs) {
    struct EXT2RenameRequest *req = (struct EXT2RenameRequest*) ARG_EBX;
    REQUIRE_USER(user_buffer_valid(ARG_EBX, sizeof(struct EXT2RenameRequest)) &&
                 user_buffer_valid((uint32_t) req->src_name, req->src_name_len) &&
                 user_buffer_valid((uint32_t) req->dst_name, req->dst_name_len) &&
                 user_buffer_valid(ARG_ECX, sizeof(int8_t)));
    *((int8_t*) ARG_ECX) = rename_entry(req->src_parent, req->src_name, req->src_name_len,
                                        req->dst_parent, req->dst_name, req->dst_name_len);
}

static void sys_cursor_move(struct CPURegister *regs) {
    kernel_move_cursor((int32_t) ARG_EBX);
}

static void sys_getpid(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_EBX, sizeof(uint32_t)));
    struct ProcessControlBlock *self = process_get_current_running_pcb();
    *((uint32_t*) ARG_EBX) = self != NULL ? self->metadata.pid : 0;
}

static void sys_set_foreground(struct CPURegister *regs) {
    uint32_t pid = ARG_EBX;
    if (pid == 0 || process_is_alive(process_get(pid))) {
        process_set_foreground(pid);
    }
}

static void sys_video_set_mode(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_ECX, sizeof(int8_t)));
    uint32_t pid = current_pid();
    int8_t result = 0;
    if (ARG_EBX == VIDEO_MODE_GRAPHICS) {
        // Only the foreground process: a background job must not take over the console
        if (process_get_foreground() != pid || !video_acquire(pid)) result = -1;
    } else {
        video_release(pid);
    }
    *((int8_t*) ARG_ECX) = result;
}

static void sys_video_blit(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_EBX, VIDEO_FRAME_SIZE));
    if (video_owned_by(current_pid())) video_blit((const uint8_t*) ARG_EBX);
}

static void sys_video_palette(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_EBX, VIDEO_PALETTE_SIZE));
    if (video_owned_by(current_pid())) video_set_palette((const uint8_t*) ARG_EBX);
}

static void sys_keyboard_raw(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_ECX, sizeof(int8_t)));
    uint32_t pid = current_pid();
    int8_t result = 0;
    if (ARG_EBX != 0) {
        if (process_get_foreground() != pid || !keyboard_raw_acquire(pid)) result = -1;
    } else {
        keyboard_raw_release(pid);
    }
    *((int8_t*) ARG_ECX) = result;
}

static void sys_key_event(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_EBX, sizeof(uint16_t)));
    *((uint16_t*) ARG_EBX) = keyboard_raw_next_event(current_pid());
}

static void sys_speaker_set(struct CPURegister *regs) {
    speaker_set(current_pid(), ARG_EBX);
}

static void sys_mouse_read(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_EBX, sizeof(struct MouseState)));
    struct MouseState state;
    mouse_read(&state);
    if (!keyboard_raw_owned_by(current_pid())) memset(&state, 0, sizeof(state));
    *((struct MouseState*) ARG_EBX) = state;
}

static void sys_page_alloc(struct CPURegister *regs) {
    REQUIRE_USER(user_buffer_valid(ARG_EBX, sizeof(uint32_t)));
    *((uint32_t*) ARG_EBX) = (uint32_t) process_allocate_page(process_get_current_running_pcb());
}

static const SyscallHandler syscall_table[SYSCALL_COUNT] = {
    [SYSCALL_READ]              = sys_read,
    [SYSCALL_READ_DIRECTORY]    = sys_read_directory,
    [SYSCALL_WRITE]             = sys_write,
    [SYSCALL_DELETE]            = sys_delete,
    [SYSCALL_GETCHAR]           = sys_getchar,
    [SYSCALL_PUTCHAR]           = sys_putchar,
    [SYSCALL_PUTS]              = sys_puts,
    [SYSCALL_KEYBOARD_ACTIVATE] = sys_keyboard_activate,
    [SYSCALL_FIND_ENTRY]        = sys_find_entry,
    [SYSCALL_CLEAR_SCREEN]      = sys_clear_screen,
    [SYSCALL_EXIT]              = sys_exit,
    [SYSCALL_EXEC]              = sys_exec,
    [SYSCALL_PS]                = sys_ps,
    [SYSCALL_KILL]              = sys_kill,
    [SYSCALL_GET_TIME]          = sys_get_time,
    [SYSCALL_PUTS_AT]           = sys_puts_at,
    [SYSCALL_WAIT]              = sys_wait,
    [SYSCALL_BEEP]              = sys_beep,
    [SYSCALL_SHUTDOWN]          = sys_shutdown,
    [SYSCALL_FRAMEBUFFER_WRITE] = sys_framebuffer_write,
    [SYSCALL_TONE]              = sys_tone,
    [SYSCALL_UPTIME_MS]         = sys_uptime_ms,
    [SYSCALL_SLEEP_MS]          = sys_sleep_ms,
    [SYSCALL_RENAME]            = sys_rename,
    [SYSCALL_CURSOR_MOVE]       = sys_cursor_move,
    [SYSCALL_GETPID]            = sys_getpid,
    [SYSCALL_SET_FOREGROUND]    = sys_set_foreground,
    [SYSCALL_VIDEO_SET_MODE]    = sys_video_set_mode,
    [SYSCALL_VIDEO_BLIT]        = sys_video_blit,
    [SYSCALL_VIDEO_PALETTE]     = sys_video_palette,
    [SYSCALL_KEYBOARD_RAW]      = sys_keyboard_raw,
    [SYSCALL_KEY_EVENT]         = sys_key_event,
    [SYSCALL_SPEAKER_SET]       = sys_speaker_set,
    [SYSCALL_PAGE_ALLOC]        = sys_page_alloc,
    [SYSCALL_MOUSE_READ]        = sys_mouse_read,
};

void syscall_handler(struct InterruptFrame frame) {
    uint32_t service = frame.cpu.general.eax;
    if (service < SYSCALL_COUNT && syscall_table[service] != NULL) {
        syscall_table[service](&frame.cpu);
    }
    // Unknown syscall numbers are ignored
}
