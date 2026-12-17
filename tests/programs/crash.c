// Deliberately misbehaving user program, used by tests/e2e.py to check that
// a crashing process is killed without taking the kernel down.
// Usage inside tapOS: crash p|d|g|s|w|u (faults) or e|l|k (exit 42 / busy loop / blocking key read)
#include <stdint.h>
#include "header/stdlib/syscall.h"
static void sys(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { __asm__ volatile("int $0x30" : : "a"(a), "b"(b), "c"(c), "d"(d) : "memory"); }
int main(int argc, char **argv) {
    if (argc < 2) return 0;
    char m = argv[1][0];
    if (m != 'e' && m != 'l' && m != 'k') sys(6, (uint32_t)"crash: about to misbehave\n", 26, 0x0E);
    if (m == 'p') { *(volatile uint32_t*)0xC0100000 = 0xDEAD; }           /* page fault on kernel page */
    if (m == 'd') { volatile int z = 0; volatile int x = 10 / z; (void)x; } /* divide by zero */
    if (m == 'g') { __asm__ volatile("cli"); }                              /* privileged instr -> GPF */
    if (m == 's') { sys(6, 0xC0100000, 64, 0x0F); }                         /* kernel pointer to syscall */
    if (m == 'w') { int8_t r; struct { void *b; char *n; uint8_t l; uint32_t p, s; uint8_t d; } __attribute__((packed)) q = {0, "intro.txt", 9, 1, 300, 0}; q.b = (void*)0xC0200000; sys(0, (uint32_t)&q, (uint32_t)&r, 0); } /* read() into kernel memory */
    if (m == 'e') { return 42; }                                            /* plain non-zero exit code */
    if (m == 'l') { for (;;) { } }                                           /* busy loop until Ctrl+C / kill */
    if (m == 'k') { char c = 0; sys(4, (uint32_t)&c, 1, 0); return c; }    /* blocking getchar, exit code = key */
    if (m == 'u') { int8_t r; sys(1, 0x80000000, (uint32_t)&r, 0); }        /* unmapped request struct for read_directory */
    sys(6, (uint32_t)"crash: survived?!\n", 18, 0x0C);
    return 0;
}
