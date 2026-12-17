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

extern void kernel_putchar(char c, uint8_t color);
extern void kernel_puts(const char* str, uint32_t count, uint8_t color);
extern void power_off(void);

struct ProcessInfo {
    uint32_t pid;
    char name[PROCESS_NAME_LENGTH_MAX];
    uint32_t state;
};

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
static void kill_current_process(const char *reason) {
    struct ProcessControlBlock *pcb = process_get_current_running_pcb();
    if (pcb != NULL) {
        if (reason != NULL) {
            kprint("\n[tapOS] Process '", 0x0C);
            kprint(pcb->metadata.name, 0x0C);
            kprint("' (pid ", 0x0C);
            kprint_dec(pcb->metadata.pid, 0x0C);
            kprint(") killed: ", 0x0C);
            kprint(reason, 0x0C);
            kprint("\n", 0x0C);
        }
        process_destroy(pcb->metadata.pid);
    }
    scheduler_switch_to_next_process();
}

static void kernel_panic(struct InterruptFrame *frame) {
    __asm__ volatile("cli");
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
        kill_current_process(exception_names[frame->int_number]);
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
#define REQUIRE_USER(cond) do { if (!(cond)) { kill_current_process("invalid pointer passed to syscall"); return; } } while (0)

/* ================================= SYSCALLS ================================== */

void syscall_handler(struct InterruptFrame frame) {
    uint32_t service = frame.cpu.general.eax;
    uint32_t ebx = frame.cpu.general.ebx;
    uint32_t ecx = frame.cpu.general.ecx;
    uint32_t edx = frame.cpu.general.edx;

    switch (service) {
        case 0: { // FS read(), on success req->buffer_size = file size
            struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ebx;
            REQUIRE_USER(user_request_valid(req, true) && user_buffer_valid(ecx, sizeof(int8_t)));
            *((int8_t*) ecx) = read_file_sized(req);
            break;
        }

        case 1: { // FS read_directory()
            struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ebx;
            REQUIRE_USER(user_request_valid(req, req->buf != NULL) && user_buffer_valid(ecx, sizeof(int8_t)));
            *((int8_t*) ecx) = read_directory(req);
            break;
        }

        case 2: { // FS write()
            struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ebx;
            REQUIRE_USER(user_request_valid(req, true) && user_buffer_valid(ecx, sizeof(int8_t)));
            *((int8_t*) ecx) = write(req);
            break;
        }

        case 3: { // FS delete()
            struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ebx;
            REQUIRE_USER(user_request_valid(req, false) && user_buffer_valid(ecx, sizeof(int8_t)));
            *((int8_t*) ecx) = delete(*req);
            break;
        }

        case 4: // Keyboard getchar()
            REQUIRE_USER(user_buffer_valid(ebx, sizeof(char)));
            get_keyboard_buffer((char*) ebx);
            break;

        case 5: // Text output putchar(char, color)
            kernel_putchar((char) ebx, (uint8_t) ecx);
            break;

        case 6: // Text output puts(str, count, color)
            REQUIRE_USER(user_buffer_valid(ebx, ecx));
            kernel_puts((const char*) ebx, ecx, (uint8_t) edx);
            break;

        case 7: // Activate keyboard input
            keyboard_state_activate();
            break;

        case 8: { // FS find_entry (Custom)
            struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) ebx;
            REQUIRE_USER(user_request_valid(req, false) && user_buffer_valid(ecx, sizeof(uint32_t)));
            *((uint32_t*) ecx) = find_entry_in_dir(req->parent_inode, req->name, req->name_len);
            break;
        }

        case 9: // Clear screen
            framebuffer_clear();
            framebuffer_set_cursor(0, 0);
            break;

        case 10: // Exit Process
            kill_current_process(NULL);
            break;

        case 11: { // Exec (Spawn Process)
            struct ProcessCreateRequest *req = (struct ProcessCreateRequest*) ebx;
            REQUIRE_USER(user_exec_request_valid(req) && user_buffer_valid(ecx, sizeof(int32_t)));
            *((int32_t*) ecx) = process_create_user_process(*req);
            break;
        }

        case 12: { // PS (List Process)
            struct ProcessInfo* user_buffer = (struct ProcessInfo*) ebx;
            uint32_t max_count = ecx;
            REQUIRE_USER(max_count <= PROCESS_COUNT_MAX &&
                         user_buffer_valid(ebx, max_count * sizeof(struct ProcessInfo)));
            uint32_t count = 0;

            for (int i = 0; i < PROCESS_COUNT_MAX && count < max_count; i++) {
                if (_process_list[i].metadata.state != PROCESS_STATE_TERMINATED &&
                    _process_list[i].metadata.pid != 0) {

                    user_buffer[count].pid = _process_list[i].metadata.pid;
                    memcpy(user_buffer[count].name, _process_list[i].metadata.name, PROCESS_NAME_LENGTH_MAX);
                    user_buffer[count].state = _process_list[i].metadata.state;
                    count++;
                }
            }
            if (count < max_count) {
                user_buffer[count].pid = 0;
            }
            break;
        }

        case 13: { // Kill Process
            struct ProcessControlBlock *self = process_get_current_running_pcb();
            if (self != NULL && self->metadata.pid == ebx) {
                // Killing yourself == exit. Do not touch the result pointer: the
                // address space it points to is about to be freed.
                kill_current_process(NULL);
                break;
            }
            REQUIRE_USER(user_buffer_valid(ecx, sizeof(bool)));
            *((bool*) ecx) = process_destroy(ebx);
            break;
        }

        case 14: { // Get Time (CMOS)
            REQUIRE_USER(user_buffer_valid(ebx, sizeof(struct CMOSMessage)));
            struct CMOSMessage temp_msg;
            cmos_read(&temp_msg); // Baca dari hardware (Kernel Mode)
            *((struct CMOSMessage*) ebx) = temp_msg;
            break;
        }

        case 15: { // Put String At (row ecx, col edx), clipped to the screen
            REQUIRE_USER(user_string_valid((const char*) ebx, FRAMEBUFFER_WIDTH * FRAMEBUFFER_HEIGHT));
            framebuffer_puts_at((uint8_t) ecx, (uint8_t) edx, (const char*) ebx, 0xF, 0);
            break;
        }

        case 16: { // Wait for Process (Syscall Wait)
            uint32_t pid = ebx;
            while (true) {
                struct ProcessControlBlock *pcb = process_get(pid);
                if (pcb == NULL || pcb->metadata.state == PROCESS_STATE_TERMINATED) {
                    break;
                }
                scheduler_switch_to_next_process();
            }
            break;
        }

        case 17: // Syscall BEEP (Speaker)
            speaker_tone(500, 40);
            break;

        case 18: // Syscall Shutdown
            power_off();
            break;

        case 19: // Syscall Direct Screen Write (Frame Buffer Update)
            REQUIRE_USER(user_buffer_valid(ebx, FRAMEBUFFER_WIDTH * FRAMEBUFFER_HEIGHT * 2));
            framebuffer_write_buffer((uint8_t*) ebx);
            break;

        case 20: // Syscall Tone (frequency ebx Hz, duration ecx ms). Frequency 0 = rest
            speaker_tone(ebx, ecx);
            break;

        case 21: // Get uptime in ms (timer ticks) into *ebx
            REQUIRE_USER(user_buffer_valid(ebx, sizeof(uint32_t)));
            *((uint32_t*) ebx) = scheduler_get_ticks();
            break;

        case 22: // Sleep ebx ms (other processes keep running)
            scheduler_sleep_ms(ebx);
            break;

        default:
            break;

    }
}
