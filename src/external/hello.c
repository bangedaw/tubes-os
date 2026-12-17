#include <stdint.h>
#include "header/stdlib/syscall.h"

// Fungsi helper untuk menghitung panjang string
int strlen(const char *str) {
    int len = 0;
    while (str[len] != 0) len++;
    return len;
}

int main(int argc, char *argv[]) {
    // 1. Sapa Dunia
    char *msg = "Hello, World! I am an external process!\n";
    syscall(SYSCALL_PUTS, (uint32_t)msg, strlen(msg), 0x0E); // 0x0E = Kuning

    // 2. Tampilkan Argumen (Bukti bahwa argc/argv passing sukses)
    if (argc > 1) {
        syscall(SYSCALL_PUTS, (uint32_t)"My arguments are:\n", 18, 0x0F);
        for (int i = 1; i < argc; i++) {
            syscall(SYSCALL_PUTS, (uint32_t)" - ", 3, 0x0F);
            syscall(SYSCALL_PUTS, (uint32_t)argv[i], strlen(argv[i]), 0x07);
            syscall(SYSCALL_PUTS, (uint32_t)"\n", 1, 0x0F);
        }
    } else {
        syscall(SYSCALL_PUTS, (uint32_t)"No arguments provided.\n", 23, 0x07);
    }

    return 0; // Return ke crt0.s -> exit syscall
}