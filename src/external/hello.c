#include <stdint.h>

// Definisi Syscall minimal (agar tidak perlu link dengan library shell)
void syscall(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    __asm__ volatile("int $0x30" : : "a"(eax), "b"(ebx), "c"(ecx), "d"(edx) : "memory");
}

// Fungsi helper untuk menghitung panjang string
int strlen(const char *str) {
    int len = 0;
    while (str[len] != 0) len++;
    return len;
}

int main(int argc, char *argv[]) {
    // 1. Sapa Dunia
    char *msg = "Hello, World! I am an external process!\n";
    syscall(6, (uint32_t)msg, strlen(msg), 0x0E); // 0x0E = Kuning

    // 2. Tampilkan Argumen (Bukti bahwa argc/argv passing sukses)
    if (argc > 1) {
        syscall(6, (uint32_t)"My arguments are:\n", 18, 0x0F);
        for (int i = 1; i < argc; i++) {
            syscall(6, (uint32_t)" - ", 3, 0x0F);
            syscall(6, (uint32_t)argv[i], strlen(argv[i]), 0x07);
            syscall(6, (uint32_t)"\n", 1, 0x0F);
        }
    } else {
        syscall(6, (uint32_t)"No arguments provided.\n", 23, 0x07);
    }

    return 0; // Return ke crt0.s -> exit syscall
}