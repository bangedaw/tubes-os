#include "header/cpu/interrupt.h"
#include "header/driver/keyboard.h"
#include "header/cpu/gdt.h"
#include "header/driver/framebuffer.h"
#include "header/filesystem/ext2.h"
#include "header/scheduler/scheduler.h"
#include "header/scheduler/scheduler.h"
#include "header/process/process.h"

extern int32_t process_create_user_process(struct EXT2DriverRequest request);
extern void scheduler_terminate_current_process(void);
extern int32_t scheduler_kill_process(uint32_t pid);
extern void scheduler_print_processes(void);
extern int8_t read_directory(struct EXT2DriverRequest *request);
extern int8_t read(struct EXT2DriverRequest request);
extern int8_t write(struct EXT2DriverRequest *request);
extern int8_t delete(struct EXT2DriverRequest request);
extern void kernel_putchar(char c, uint8_t color);
extern void kernel_puts(const char* str, uint32_t count, uint8_t color);
extern uint32_t find_entry_in_dir(uint32_t parent_inode_number, const char *name, uint8_t name_len);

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

void syscall_handler(struct InterruptFrame frame);

void main_interrupt_handler(struct InterruptFrame frame) {
    switch (frame.int_number) {

        case 0xE:
            // Page Fault!
            kernel_puts("PAGE FAULT!\n", 12, 0x0C);
            while(1);
            break;

        case 0x30: // System Call
            syscall_handler(frame);
            break;

        case PIC1_OFFSET + IRQ_TIMER:
            pic_ack(frame.int_number);
            scheduler_switch_to_next_process();
            break;

        case PIC1_OFFSET + IRQ_KEYBOARD: // Vektor 0x21
            keyboard_isr();
            pic_ack(frame.int_number); // ACK untuk Hardware IRQ
            break;

        // Default handler untuk IRQ lain
        default:
            if (frame.int_number >= PIC1_OFFSET && frame.int_number <= PIC2_OFFSET + 7) {
                pic_ack(frame.int_number);
            }
            break;
    }
}

void activate_keyboard_interrupt(void) {
    out(PIC1_DATA, in(PIC1_DATA) & ~(1 << IRQ_KEYBOARD));
}

void syscall_handler(struct InterruptFrame frame) {
    uint32_t service = frame.cpu.general.eax;

    switch (service) {
        case 0: // FS read()
            // Peringatan: Kita harus memvalidasi pointer ini!
            // Tapi untuk saat ini, kita ikuti buku panduan.
            *((int8_t*) frame.cpu.general.ecx) = read(
                *(struct EXT2DriverRequest*) frame.cpu.general.ebx
            );
            break;

        case 1: // FS read_directory()
             *((int8_t*) frame.cpu.general.ecx) = read_directory(
                (struct EXT2DriverRequest*) frame.cpu.general.ebx
            );
            break;

        case 2: // FS write()
            // Mengambil struct BY POINTER
            *((int8_t*) frame.cpu.general.ecx) = write(
                (struct EXT2DriverRequest*) frame.cpu.general.ebx
            );
            break;

        case 3: // FS delete()
            // Mengambil struct BY VALUE
            *((int8_t*) frame.cpu.general.ecx) = delete(
                *(struct EXT2DriverRequest*) frame.cpu.general.ebx
            );
            break;

        case 4: // Keyboard getchar()
            get_keyboard_buffer((char*) frame.cpu.general.ebx);
            break;

        case 5: // Text output putchar()
            kernel_putchar(
                (char)frame.cpu.general.ebx,  // Karakter (ebx)
                (uint8_t)frame.cpu.general.ecx // Warna (ecx)
            );
            break;

        case 6: // Text output puts()
            kernel_puts(
                (const char*) frame.cpu.general.ebx,
                (uint32_t) frame.cpu.general.ecx,
                (uint8_t) frame.cpu.general.edx
            );
            break;

        case 7: // Activate keyboard input
            keyboard_state_activate();
            break;

        case 8: // FS find_entry (Custom)
            {
                struct EXT2DriverRequest *req = (struct EXT2DriverRequest*) frame.cpu.general.ebx;
                *((uint32_t*) frame.cpu.general.ecx) = find_entry_in_dir(
                    req->parent_inode,
                    req->name,
                    req->name_len
                );
            }
            break;
        case 9:
            framebuffer_clear();
            framebuffer_set_cursor(0, 0);
            break;
        
        case 10: // process exit()
            scheduler_terminate_current_process();
            break;

        case 11: // exec
            *((int32_t*) frame.cpu.general.ecx) =
                process_create_user_process(
                    *(struct EXT2DriverRequest*) frame.cpu.general.ebx
                );
            break;


        case 12: // kill(pid)
            *((int32_t*) frame.cpu.general.ecx) =
                scheduler_kill_process((uint32_t) frame.cpu.general.ebx);
            break;

        case 13: // ps()
            scheduler_print_processes();
            break;
        
            
        default:
            break;
    }
}