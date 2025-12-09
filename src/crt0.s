global _start
extern main

section .crt0
_start:
    call main
    mov ebx,eax
    mov eax, 10
    int 0x30
.hang:
    jmp .hang