ENTRY(_start)

SECTIONS {
    . = 0x00000000;

    .text ALIGN(4): {
        *(.crt0)
        *(.text .text.*)
    }

    .rodata ALIGN(4): {
        *(.rodata*)
    }

    .data ALIGN(4): {
        *(.data .data.*)
    }

    .bss ALIGN(4): {
        *(COMMON)
        *(.bss .bss.*)
    }

    _linker_user_program_end = .;

    ASSERT ((_linker_user_program_end <= 1 * 1024 * 1024), "Error: User program linking result is more than 1 MiB")
}