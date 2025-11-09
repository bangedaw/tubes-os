#include "header/cpu/interrupt.h"
#include "header/driver/keyboard.h"
#include "header/cpu/gdt.h" // Diperlukan untuk GDT_KERNEL_DATA_SEGMENT_SELECTOR
#include "header/driver/framebuffer.h" // Diperlukan untuk Page Fault handler
#include "header/driver/framebuffer.h"
#include "header/filesystem/ext2.h"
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
/**
 * Syscall handler.
 * Dipanggil dari main_interrupt_handler ketika int_number == 0x30.
 * Register 'frame' berisi nilai register user mode.
 */
void syscall(struct InterruptFrame frame) {
    uint32_t eax = frame.cpu.general_and_stack.eax;
    uint32_t ebx = frame.cpu.general_and_stack.ebx;
    uint32_t ecx = frame.cpu.general_and_stack.ecx;
    uint32_t edx = frame.cpu.general_and_stack.edx;
    
    // Pointer untuk menyimpan return code (jika ada)
    int8_t* retcode_ptr;

    switch (eax) {
        // --- Filesystem Syscalls ---
        case 0: // FS read()
            retcode_ptr = (int8_t*) ecx;
            *retcode_ptr = read(*(struct EXT2DriverRequest*) ebx);
            break;
            
        case 1: // FS read_directory()
            retcode_ptr = (int8_t*) ecx;
            *retcode_ptr = read_directory((struct EXT2DriverRequest*) ebx);
            break;

        case 2: // FS write()
            retcode_ptr = (int8_t*) ecx;
            *retcode_ptr = write((struct EXT2DriverRequest*) ebx);
            break;

        case 3: // FS delete()
            retcode_ptr = (int8_t*) ecx;
            *retcode_ptr = delete(*(struct EXT2DriverRequest*) ebx);
            break;

        // --- Keyboard/Framebuffer Syscalls ---
        case 4: // Keyboard getchar()
            get_keyboard_buffer((char*) ebx);
            break;

        case 5: // Framebuffer putchar()
            // ebx: char, ecx: fg color
            framebuffer_putchar((char) ebx, (uint8_t) ecx, 0); // Bg color 0 (hitam)
            break;

        case 6: // Framebuffer puts()
            // ebx: char* str, edx: fg color
            // Kita abaikan ecx (count) dan andalkan null-terminator
            framebuffer_puts((const char*) ebx, (uint8_t) edx, 0);
            break;

        case 7: // Activate keyboard
            keyboard_state_activate();
            break;
            
        default:
            // Syscall tidak dikenal
            break;
    }
}

void main_interrupt_handler(struct InterruptFrame frame) {
    switch (frame.int_number) {
        // PERBAIKAN: Menambahkan Page Fault Handler untuk debugging
        //
        case 0xE: // Page Fault
            framebuffer_write(0, 0, 'P', 0xF, 0x4); // 'P' on Red
            framebuffer_write(0, 1, 'F', 0xF, 0x4); // 'F' on Red
            // Halt the system
            __asm__ volatile("cli");
            while(1);
            break;

        case PIC1_OFFSET + IRQ_KEYBOARD: // Vektor 0x21
            keyboard_isr();
            break;
        case 0x30:
            syscall(frame);
            break;
    }

    if (frame.int_number >= PIC1_OFFSET && frame.int_number <= PIC2_OFFSET + 7) {
        pic_ack(frame.int_number);
    }
}

void activate_keyboard_interrupt(void) {
    out(PIC1_DATA, in(PIC1_DATA) & ~(1 << IRQ_KEYBOARD));
}