extern main_interrupt_handler
global isr_stub_table

; PERBAIKAN: Menambahkan section ini untuk memperbaiki warning linker
section .note.GNU-stack noalloc noexec nowrite progbits

; Generic handler section for interrupt
call_generic_handler:
    ; Expected stack state at this label
    ; [esp + 4]  error code
    ; [esp + 0]  int_number
    ;
    ; (CPU-pushed state starts at [esp + 8])

    ; --- PERBAIKAN KRITIS ---
    ; Urutan push HARUS sesuai dengan struct CPURegister di interrupt.h
    
    ; 1. Push segment registers
    ; (gs didorong terakhir -> alamat terendah)
    push ds
    push es
    push fs
    push gs
    
    ; 2. Push general, stack, dan index registers (Sesuai urutan PUSHAD)
    ; (edi didorong terakhir -> alamat terendah di blok ini)
    pushad
    ; --- AKHIR PERBAIKAN ---

    ; Set segment registers to kernel_data (0x10) before handling interrupt
    push eax
    mov ax, 0x10 ; GDT_KERNEL_DATA_SEGMENT_SELECTOR
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    pop eax

    ; Call the C function
    ; Parameter 'frame' (struct InterruptFrame) sekarang akan
    ; secara benar me-map ke register yang di-push di atas.
    call main_interrupt_handler

    ; Restore general-purpose & index register
    popad

    ; Restore segment registers (urutan dibalik dari push)
    pop gs
    pop fs
    pop es
    pop ds

    ; Restore the esp (interrupt number & error code)
    add esp, 8

    ; Return to the code that got interrupted
    sti
    iret


; Macro for creating interrupt handler that only push interrupt number
; Stack will have these value that pushed automatically by CPU
; [esp + 20] ss  (Only for inter-privilege)
; [esp + 16] esp (Only for inter-privilege)
; [esp + 12] eflags
; [esp + 8 ] cs
; [esp + 4 ] eip
; [esp + 0 ] error code (dummy, 0)
%macro no_error_code_interrupt_handler 1
interrupt_handler_%1:
    push    dword 0                 ; push 0 as error code
    push    dword %1                ; push the interrupt number
    jmp     call_generic_handler    ; jump to the common handler
%endmacro

; Macro for interrupt handler that pushes CPU error code
; [esp + 20] ss  (Only for inter-privilege)
; [esp + 16] esp (Only for inter-privilege)
; [esp + 12] eflags
; [esp + 8 ] cs
; [esp + 4 ] eip
; [esp + 0 ] error code (dari CPU)
%macro error_code_interrupt_handler 1
interrupt_handler_%1:
    ; (CPU sudah mendorong error code)
    push    dword %1                ; push the interrupt number
    jmp     call_generic_handler
%endmacro

; CPU exception handlers
no_error_code_interrupt_handler 0  ; 0x0  - Division by zero
no_error_code_interrupt_handler 1  ; 0x1  - Debug Exception
no_error_code_interrupt_handler 2  ; 0x2  - NMI, Non-Maskable Interrupt
no_error_code_interrupt_handler 3  ; 0x3  - Breakpoint Exception
no_error_code_interrupt_handler 4  ; 0x4  - INTO Overflow
no_error_code_interrupt_handler 5  ; 0x5  - Out of Bounds
no_error_code_interrupt_handler 6  ; 0x6  - Invalid Opcode
no_error_code_interrupt_handler 7  ; 0x7  - Device Not Available
error_code_interrupt_handler    8  ; 0x8  - Double Fault
no_error_code_interrupt_handler 9  ; 0x9  - Deprecated
error_code_interrupt_handler    10 ; 0xA  - Invalid TSS
error_code_interrupt_handler    11 ; 0xB  - Segment Not Present
error_code_interrupt_handler    12 ; 0xC  - Stack-Segment Fault
error_code_interrupt_handler    13 ; 0xD  - General Protection Fault
error_code_interrupt_handler    14 ; 0xE  - Page Fault
no_error_code_interrupt_handler 15 ; 0xF  - Reserved
no_error_code_interrupt_handler 16 ; 0x10 - x87 Floating-Point Exception
error_code_interrupt_handler    17 ; 0x11 - Alignment Check Exception
no_error_code_interrupt_handler 18 ; 0x12 - Machine Check Exception
no_error_code_interrupt_handler 19 ; 0x13 - SIMD Floating-Point Exception
no_error_code_interrupt_handler 20 ; 0x14 - Virtualization Exception
no_error_code_interrupt_handler 21 ; 0x15 - Control Protection Exception
no_error_code_interrupt_handler 22 ; 0x16 - Reserved
no_error_code_interrupt_handler 23 ; 0x17 - Reserved
no_error_code_interrupt_handler 24 ; 0x18 - Reserved
no_error_code_interrupt_handler 25 ; 0x19 - Reserved
no_error_code_interrupt_handler 26 ; 0x1A - Reserved
no_error_code_interrupt_handler 27 ; 0x1B - Reserved
no_error_code_interrupt_handler 28 ; 0x1C - Hypervisor Injection Exception
no_error_code_interrupt_handler 29 ; 0x1D - VMM Communication Exception
error_code_interrupt_handler    30 ; 0x1E - Security Exception
no_error_code_interrupt_handler 31 ; 0x1F - Reserved

; User defined interrupt handler (PIC)
; 32 - 0x20 - IRQ0:  Programmable Interval Timer
; 33 - 0x21 - IRQ1:  Keyboard
; ...
%assign i 32 
%rep    32
no_error_code_interrupt_handler i
%assign i i+1 
%endrep



; ISR stub table, useful for reducing code repetition
isr_stub_table:
    %assign i 0 
    %rep    64 
    dd interrupt_handler_%+i
    %assign i i+1 
    %endrep