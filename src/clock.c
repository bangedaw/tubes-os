#include <stdint.h>
#include "header/driver/cmos.h" // Menggunakan struct definition saja

// Definisi ulang Syscall wrapper agar mandiri
void syscall(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    __asm__ volatile("int $0x30" : : "a"(eax), "b"(ebx), "c"(ecx), "d"(edx) : "memory");
}

int main(void) {
    struct CMOSMessage current_time;
    char time_str[] = "00:00:00"; 

    while (1) {
        // Syscall 14: Get Time (CMOS)
        // Kernel akan mengisi struct current_time
        syscall(14, (uint32_t)&current_time, 0, 0);

        time_str[0] = (current_time.hour / 10) + '0';
        time_str[1] = (current_time.hour % 10) + '0';
        time_str[3] = (current_time.minute / 10) + '0';
        time_str[4] = (current_time.minute % 10) + '0';
        time_str[6] = (current_time.second / 10) + '0';
        time_str[7] = (current_time.second % 10) + '0';

        syscall(15, (uint32_t)time_str, 24, 71);
        
        // Syscall 22: sleep. Proses lain tetap jalan dan CPU tidak dibuang
        // untuk busy-loop (dulu clock memakan ~separuh waktu CPU).
        syscall(22, 250, 0, 0);
    }
    return 0;
}