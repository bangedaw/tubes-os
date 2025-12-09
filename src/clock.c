#include <stdint.h>

struct Time {
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
};

extern void syscall(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx);

static void get_time(struct Time *t) {
    syscall(14, (uint32_t)t, 0, 0);   // nomor syscall waktu
}

static void putstr(const char *s) {
    // syscall print string kamu (sesuai yang sudah dipakai di shell)
    // misal: eax=6, ebx=char*, ecx=length, edx=attrib
    int len = 0;
    while (s[len]) len++;
    syscall(6, (uint32_t)s, (uint32_t)len, 0x0F);
}

int main(void) {
    char buf[16];

    putstr("Clock running..\n");

    while (1) {
        struct Time t;
        get_time(&t);

        buf[0] = '0' + t.hour / 10;
        buf[1] = '0' + t.hour % 10;
        buf[2] = ':';
        buf[3] = '0' + t.minute / 10;
        buf[4] = '0' + t.minute % 10;
        buf[5] = ':';
        buf[6] = '0' + t.second / 10;
        buf[7] = '0' + t.second % 10;
        buf[8] = '\n';
        buf[9] = 0;

        putstr(buf);

        // delay ~1 detik dengan busy-wait sederhana
        for (volatile uint32_t i = 0; i < 10000000; i++);
    }

    return 0;
}

void syscall(uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    __asm__ volatile("mov %0, %%ebx" : : "r"(ebx));
    __asm__ volatile("mov %0, %%ecx" : : "r"(ecx));
    __asm__ volatile("mov %0, %%edx" : : "r"(edx));
    __asm__ volatile("mov %0, %%eax" : : "r"(eax));
    __asm__ volatile("int $0x30");
}
